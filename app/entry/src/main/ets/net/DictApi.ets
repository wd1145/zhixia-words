import { http } from '@kit.NetworkKit';

export interface DictEntry {
  ph: string;
  meanings: string[];
  spellingOk: boolean;
  suggestions: string[];
}

export interface DictForm {
  en: string;
  ph: string;
  pos: string;
  meanings: string[];
}

interface ChatMessage {
  role: string;
  content: string;
}

interface ChatBody {
  model: string;
  temperature: number;
  messages: ChatMessage[];
}

interface ChatChoice {
  message: ChatMessage;
}

interface ChatResp {
  choices: ChatChoice[];
}

interface DictJson {
  ph?: string;
  meanings?: string[];
  cn?: string[];
  meaning?: string;
  spelling_ok?: boolean;
  suggestions?: string[];
  corrected?: string;
}

interface FamilyFormJson {
  en?: string;
  ph?: string;
  pos?: string;
  meanings?: string[];
  cn?: string[];
}

interface FamilyJson {
  forms?: FamilyFormJson[];
}

const SYS: string = '你是英汉词典。针对用户给出的英文单词或短语，返回音标和 2-5 个常见中文释义（按常用程度排序）。\n' +
  '释义前写词性，如 "n. 苹果"、"v. 吃"、"adj. 大的"。\n' +
  '同时复核拼写：如果输入明显拼错、不对应任何常见英文单词，把 spelling_ok 设为 false，' +
  '并在 suggestions 里给出 1-3 个最可能的正确拼写（meanings 留空）；否则 spelling_ok 为 true。\n' +
  '只输出 JSON，不要解释，不要 markdown 代码块：\n' +
  '{"ph":"/ˈæpl/","meanings":["n. 苹果","n. 苹果树"],"spelling_ok":true,"suggestions":[]}';

const SYS_FAMILY: string = '你是英语词汇老师。给定一个英文单词，列出它的词性转化衍生词（同根派生词，不同词性为主），' +
  '例如 develop → development / developer / developmental；最多 8 个，不要包含输入词本身。\n' +
  '每项给出：en（拼写）、ph（音标）、pos（词性缩写如 n./v./adj./adv.）、meanings（1-2 个中文释义，释义前带词性）。\n' +
  '只列真实存在的常见单词，不要臆造。只输出 JSON，不要解释，不要 markdown 代码块：\n' +
  '{"forms":[{"en":"development","ph":"/dɪˈveləpmənt/","pos":"n.","meanings":["n. 发展","n. 开发"]}]}';

/** 与 Android 版 Dict.kt 相同的 DeepSeek 查词接口。 */
export class DictApi {
  static extractJson(s: string): string {
    const a = s.indexOf('{');
    const b = s.lastIndexOf('}');
    return a >= 0 && b > a ? s.substring(a, b + 1) : s;
  }

  static async lookup(key: string, word: string): Promise<DictEntry> {
    const apiKey = key.trim();
    if (apiKey.length === 0) {
      throw new Error('未设置 DeepSeek API Key');
    }
    const w = word.trim();
    if (w.length === 0) {
      throw new Error('单词为空');
    }

    const sysMsg: ChatMessage = { role: 'system', content: SYS };
    const userMsg: ChatMessage = { role: 'user', content: w };
    const body: ChatBody = {
      model: 'deepseek-chat',
      temperature: 0,
      messages: [sysMsg, userMsg]
    };

    const req = http.createHttp();
    try {
      const resp = await req.request('https://api.deepseek.com/chat/completions', {
        method: http.RequestMethod.POST,
        header: {
          'Content-Type': 'application/json',
          'Authorization': 'Bearer ' + apiKey
        },
        extraData: JSON.stringify(body),
        connectTimeout: 15000,
        readTimeout: 60000,
        expectDataType: http.HttpDataType.STRING
      });
      const raw = resp.result as string;
      if (resp.responseCode !== http.ResponseCode.OK) {
        const snip = raw.length > 200 ? raw.substring(0, 200) : raw;
        throw new Error('HTTP ' + resp.responseCode + ': ' + snip);
      }

      const parsed = JSON.parse(raw) as ChatResp;
      if (parsed.choices === undefined || parsed.choices.length === 0) {
        throw new Error('接口返回无 choices');
      }
      const content = parsed.choices[0].message.content.trim();
      if (content.length === 0) {
        throw new Error('接口返回空内容');
      }

      let obj: DictJson;
      try {
        obj = JSON.parse(DictApi.extractJson(content)) as DictJson;
      } catch (e) {
        throw new Error('解析失败: ' + content.substring(0, 120));
      }

      const entry: DictEntry = { ph: '', meanings: [], spellingOk: true, suggestions: [] };
      entry.ph = obj.ph === undefined ? '' : obj.ph.trim();
      entry.spellingOk = obj.spelling_ok === false ? false : true;
      if (obj.suggestions !== undefined) {
        for (let i = 0; i < obj.suggestions.length; i++) {
          const s = obj.suggestions[i].trim().toLowerCase();
          if (s.length > 0 && entry.suggestions.indexOf(s) < 0) {
            entry.suggestions.push(s);
          }
        }
      }
      if (obj.corrected !== undefined) {
        const c = obj.corrected.trim().toLowerCase();
        if (c.length > 0 && entry.suggestions.indexOf(c) < 0) {
          entry.suggestions.unshift(c);
        }
      }

      let arr: string[] | undefined = obj.meanings;
      if (arr === undefined) {
        arr = obj.cn;
      }
      if (arr !== undefined) {
        for (let i = 0; i < arr.length; i++) {
          const s = arr[i].trim();
          if (s.length > 0) {
            entry.meanings.push(s);
          }
        }
      }
      if (entry.meanings.length === 0 && obj.meaning !== undefined) {
        const single = obj.meaning.trim();
        if (single.length > 0) {
          entry.meanings.push(single);
        }
      }
      return entry;
    } finally {
      req.destroy();
    }
  }

  /** AI 整理词性转化衍生词（本地词典未收录的补充）。 */
  static async family(key: string, word: string): Promise<DictForm[]> {
    const apiKey = key.trim();
    const w = word.trim();
    const forms: DictForm[] = [];
    if (apiKey.length === 0 || w.length === 0) {
      return forms;
    }
    const sysMsg: ChatMessage = { role: 'system', content: SYS_FAMILY };
    const userMsg: ChatMessage = { role: 'user', content: w };
    const body: ChatBody = {
      model: 'deepseek-chat',
      temperature: 0,
      messages: [sysMsg, userMsg]
    };

    const req = http.createHttp();
    try {
      const resp = await req.request('https://api.deepseek.com/chat/completions', {
        method: http.RequestMethod.POST,
        header: {
          'Content-Type': 'application/json',
          'Authorization': 'Bearer ' + apiKey
        },
        extraData: JSON.stringify(body),
        connectTimeout: 15000,
        readTimeout: 45000,
        expectDataType: http.HttpDataType.STRING
      });
      if (resp.responseCode !== http.ResponseCode.OK) {
        throw new Error('HTTP ' + resp.responseCode);
      }
      const raw = resp.result as string;
      const parsed = JSON.parse(raw) as ChatResp;
      if (parsed.choices === undefined || parsed.choices.length === 0) {
        throw new Error('接口返回无 choices');
      }
      const content = parsed.choices[0].message.content.trim();
      let obj: FamilyJson;
      try {
        obj = JSON.parse(DictApi.extractJson(content)) as FamilyJson;
      } catch (e) {
        throw new Error('解析失败');
      }
      if (obj.forms === undefined) {
        return forms;
      }
      const seen = new Set<string>();
      for (let i = 0; i < obj.forms.length && forms.length < 10; i++) {
        const f = obj.forms[i];
        if (f.en === undefined) {
          continue;
        }
        const en: string = f.en.trim();
        const low: string = en.toLowerCase();
        if (en.length < 2 || en.length > 40 || en.indexOf(' ') >= 0 || seen.has(low)) {
          continue;
        }
        if (en.match(/^[A-Za-z][A-Za-z'-]*$/) === null) {
          continue;
        }
        const item: DictForm = {
          en: en,
          ph: f.ph === undefined ? '' : f.ph.trim(),
          pos: f.pos === undefined ? '' : f.pos.trim(),
          meanings: []
        };
        let arr: string[] | undefined = f.meanings;
        if (arr === undefined) {
          arr = f.cn;
        }
        if (arr !== undefined) {
          for (let k = 0; k < arr.length; k++) {
            const s = arr[k].trim();
            if (s.length > 0) {
              item.meanings.push(s);
            }
          }
        }
        if (item.meanings.length === 0) {
          continue;
        }
        seen.add(low);
        forms.push(item);
      }
      return forms;
    } finally {
      req.destroy();
    }
  }
}
