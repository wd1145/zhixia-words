import { fileIo as fs } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';
import { http } from '@kit.NetworkKit';
import { util } from '@kit.ArkTS';
import { DeviceApi } from '../net/DeviceApi';
import { Word, mondayOf } from './Types';

/**
 * 单词发音包。
 *
 * 设备端目录结构（与固件的周文件夹一致）：
 *   /ZhiXia/wordlists/2026-10-05/words.txt
 *   /ZhiXia/wordlists/2026-10-05/adolescent.mp3
 *
 * 上传走设备 GET /fsput?p=<绝对路径>，固件会自动建父目录。
 */
export interface PronStats {
  total: number;
  uploaded: number;
  skipped: number;
  failed: number;
  noAudio: number;
}

export interface PronProgress {
  index: number;
  total: number;
  word: string;
  msg: string;
}

interface WeekList {
  ok: boolean;
  names: Set<string>;
}

interface AudioBlob {
  data: Uint8Array;
  ext: string;
}

const API_MP3: string = 'https://dict.youdao.com/dictvoice?type=1&audio=';
const API_WAV: string = 'https://dict.youdao.com/dictvoice?type=2&audio=';
const BOUNDARY: string = '----CydPronBoundary7d3f';
const AUDIO_ROOT: string = '/ZhiXia/wordlists';

/** 单词 -> 安全文件名（小写，非字母数字转下划线，压缩连续下划线） */
export function pronFileBase(word: string): string {
  const s: string = word.trim().toLowerCase();
  let out: string = '';
  let lastUnderscore: boolean = false;
  for (let i = 0; i < s.length; i++) {
    const c: string = s.charAt(i);
    const ok: boolean = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (ok) {
      out += c;
      lastUnderscore = false;
    } else if (!lastUnderscore && out.length > 0) {
      out += '_';
      lastUnderscore = true;
    }
  }
  while (out.length > 0 && out.endsWith('_')) {
    out = out.substring(0, out.length - 1);
  }
  return out;
}

function isMp3(b: Uint8Array): boolean {
  if (b.length < 4) {
    return false;
  }
  if (b[0] === 0x49 && b[1] === 0x44 && b[2] === 0x33) {
    return true; // ID3
  }
  return b[0] === 0xFF && (b[1] & 0xE0) === 0xE0;
}

function isWav(b: Uint8Array): boolean {
  return b.length >= 12 && b[0] === 0x52 && b[1] === 0x49 && b[2] === 0x46 && b[3] === 0x46;
}

export class PronPack {
  private dir: string = '';

  init(ctx: common.UIAbilityContext): void {
    this.dir = ctx.filesDir + '/pron';
    try {
      if (!fs.accessSync(this.dir)) {
        fs.mkdirSync(this.dir);
      }
    } catch (e) {
      // 已存在
    }
  }

  // ---------- 本地缓存 ----------

  private localPath(fname: string): string {
    return this.dir + '/' + fname;
  }

  private hasLocal(fname: string): boolean {
    try {
      return fs.accessSync(this.localPath(fname));
    } catch (e) {
      return false;
    }
  }

  private readLocal(fname: string): Uint8Array {
    const st = fs.statSync(this.localPath(fname));
    const buf = new ArrayBuffer(st.size);
    const file = fs.openSync(this.localPath(fname), fs.OpenMode.READ_ONLY);
    try {
      fs.readSync(file.fd, buf);
    } finally {
      fs.closeSync(file);
    }
    return new Uint8Array(buf);
  }

  private writeLocal(fname: string, data: Uint8Array): void {
    const file = fs.openSync(this.localPath(fname), fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
    try {
      fs.writeSync(file.fd, data.buffer);
    } finally {
      fs.closeSync(file);
    }
  }

  // ---------- 下载 ----------

  private async fetchBuf(url: string): Promise<Uint8Array> {
    const req = http.createHttp();
    try {
      const resp = await req.request(url, {
        method: http.RequestMethod.GET,
        header: { 'User-Agent': 'Mozilla/5.0', 'Accept': 'audio/mpeg,audio/wav,*/*' },
        connectTimeout: 8000,
        readTimeout: 20000,
        expectDataType: http.HttpDataType.ARRAY_BUFFER
      });
      if (resp.responseCode !== http.ResponseCode.OK) {
        return new Uint8Array(0);
      }
      const ab = resp.result as ArrayBuffer;
      return ab === undefined || ab === null ? new Uint8Array(0) : new Uint8Array(ab);
    } catch (e) {
      return new Uint8Array(0);
    } finally {
      req.destroy();
    }
  }

  /** 拉取发音：优先 MP3（体积小 10 倍），退化为 WAV */
  private async fetchAudio(word: string): Promise<AudioBlob | null> {
    const q: string = encodeURIComponent(word);
    const m = await this.fetchBuf(API_MP3 + q);
    if (isMp3(m)) {
      return { data: m, ext: 'mp3' };
    }
    const w = await this.fetchBuf(API_WAV + q);
    if (isWav(w)) {
      return { data: w, ext: 'wav' };
    }
    if (w.length > 0) {
      return { data: w, ext: 'wav' };
    }
    if (m.length > 0) {
      return { data: m, ext: 'mp3' };
    }
    return null;
  }

  // ---------- 上传 ----------

  private async uploadOne(base: string, remotePath: string, fname: string, data: Uint8Array): Promise<void> {
    const enc = new util.TextEncoder();
    const head: string = '--' + BOUNDARY + '\r\n' +
      'Content-Disposition: form-data; name="f"; filename="' + fname + '"\r\n' +
      'Content-Type: application/octet-stream\r\n\r\n';
    const tail: string = '\r\n--' + BOUNDARY + '--\r\n';
    const hb: Uint8Array = enc.encodeInto(head);
    const tb: Uint8Array = enc.encodeInto(tail);
    const body = new Uint8Array(hb.length + data.length + tb.length);
    body.set(hb, 0);
    body.set(data, hb.length);
    body.set(tb, hb.length + data.length);

    const url: string = base + '/fsput?p=' + encodeURIComponent(remotePath);
    const req = http.createHttp();
    try {
      const resp = await req.request(url, {
        method: http.RequestMethod.POST,
        header: { 'Content-Type': 'multipart/form-data; boundary=' + BOUNDARY },
        extraData: body.buffer as ArrayBuffer,
        connectTimeout: 8000,
        readTimeout: 30000,
        expectDataType: http.HttpDataType.STRING
      });
      if (resp.responseCode !== http.ResponseCode.OK) {
        throw new Error('HTTP ' + resp.responseCode);
      }
      const s: string = resp.result as string;
      if (s.indexOf('OK') < 0) {
        throw new Error('设备返回 ' + s.trim());
      }
    } finally {
      req.destroy();
    }
  }

  /** 读某周目录下已有文件；ok=false 表示设备没响应 */
  private async listWeek(base: string, week: string): Promise<WeekList> {
    const names = new Set<string>();
    try {
      const txt: string = await DeviceApi.get(base + '/ls?p=' + encodeURIComponent(AUDIO_ROOT + '/' + week));
      const lines: string[] = txt.split('\n');
      for (let i = 0; i < lines.length; i++) {
        const line: string = lines[i].replace('\r', '');
        if (line.length === 0 || line.indexOf('[D] ') === 0) {
          continue;
        }
        const tab: number = line.indexOf('\t');
        const name: string = tab > 0 ? line.substring(0, tab).trim() : line.trim();
        if (name.length > 0) {
          names.add(name);
        }
      }
      return { ok: true, names: names };
    } catch (e) {
      return { ok: false, names: names };
    }
  }

  // ---------- 手机上发声用：保证本地有缓存 ----------

  async ensureLocalFile(word: string): Promise<string> {
    const fbase: string = pronFileBase(word);
    if (fbase.length === 0) {
      throw new Error('单词为空');
    }
    const mp3: string = fbase + '.mp3';
    const wav: string = fbase + '.wav';
    if (this.hasLocal(mp3)) {
      return this.localPath(mp3);
    }
    if (this.hasLocal(wav)) {
      return this.localPath(wav);
    }
    const blob = await this.fetchAudio(word);
    if (blob === null) {
      throw new Error('发音接口无返回');
    }
    const name: string = fbase + '.' + blob.ext;
    this.writeLocal(name, blob.data);
    return this.localPath(name);
  }

  // ---------- 主流程 ----------

  /** 取词的本地音频（缓存优先），返回数据与扩展名 */
  private async ensureBytes(word: string): Promise<AudioBlob> {
    const fbase: string = pronFileBase(word);
    const mp3: string = fbase + '.mp3';
    const wav: string = fbase + '.wav';
    if (this.hasLocal(mp3)) {
      return { data: this.readLocal(mp3), ext: 'mp3' };
    }
    if (this.hasLocal(wav)) {
      return { data: this.readLocal(wav), ext: 'wav' };
    }
    const blob = await this.fetchAudio(word);
    if (blob === null) {
      throw new Error('发音接口无返回');
    }
    this.writeLocal(fbase + '.' + blob.ext, blob.data);
    return blob;
  }

  /** 去重：按「周 + 文件名」唯一 */
  private uniqueItems(words: Word[]): Word[] {
    const items: Word[] = [];
    const seen = new Set<string>();
    for (let i = 0; i < words.length; i++) {
      const w: Word = words[i];
      const en: string = w.en.trim();
      if (en.length === 0) {
        continue;
      }
      const week: string = mondayOf(w.date);
      const fb: string = pronFileBase(en);
      if (week.length === 0 || fb.length === 0) {
        continue;
      }
      const key: string = week + '/' + fb;
      if (seen.has(key)) {
        continue;
      }
      seen.add(key);
      items.push(w);
    }
    return items;
  }

  /** 本地是否已有该词音频 */
  private hasLocalAudio(w: Word): boolean {
    const fb: string = pronFileBase(w.en);
    return this.hasLocal(fb + '.mp3') || this.hasLocal(fb + '.wav');
  }

  /** 本地已缓存音频的词数（用于界面显示） */
  countLocal(words: Word[]): number {
    const items: Word[] = this.uniqueItems(words);
    let n: number = 0;
    for (let i = 0; i < items.length; i++) {
      if (this.hasLocalAudio(items[i])) {
        n++;
      }
    }
    return n;
  }

  /**
   * 第一步：只下载「手机本地还没有的」，已有的直接跳过。
   * total = 本次待处理数量；skipped = 已有数量。
   */
  async generate(words: Word[], onProgress: (p: PronProgress) => void): Promise<PronStats> {
    const stats: PronStats = { total: 0, uploaded: 0, skipped: 0, failed: 0, noAudio: 0 };
    const items: Word[] = this.uniqueItems(words);

    const pending: Word[] = [];
    for (let i = 0; i < items.length; i++) {
      if (this.hasLocalAudio(items[i])) {
        stats.skipped++;
      } else {
        pending.push(items[i]);
      }
    }
    stats.total = pending.length;
    if (pending.length === 0) {
      return stats;
    }

    for (let i = 0; i < pending.length; i++) {
      const w: Word = pending[i];
      const fbase: string = pronFileBase(w.en);
      let done: boolean = false;
      let lastMsg: string = '';
      // 失败重试 3 次，规避网络抖动
      for (let attempt = 0; attempt < 3 && !done; attempt++) {
        try {
          const blob = await this.ensureBytes(w.en);
          stats.uploaded++;
          done = true;
          onProgress({
            index: i + 1, total: pending.length, word: w.en,
            msg: '已生成 ' + fbase + '.' + blob.ext + ' (' + Math.round(blob.data.length / 1024) + 'KB)'
          });
        } catch (e) {
          const err = e as Error;
          lastMsg = (err.message === undefined ? '未知' : err.message);
        }
      }
      if (!done) {
        stats.failed++;
        stats.noAudio++;
        onProgress({
          index: i + 1, total: pending.length, word: w.en,
          msg: '生成失败（重试 3 次）：' + lastMsg
        });
      }
    }
    return stats;
  }

  /**
   * 第二步：只上传「设备上还没有的」。
   * total = 本次待上传数量；skipped = 设备已有；failed = 本地缺失或上传失败。
   */
  async uploadAll(base: string, words: Word[], onProgress: (p: PronProgress) => void): Promise<PronStats> {
    const stats: PronStats = { total: 0, uploaded: 0, skipped: 0, failed: 0, noAudio: 0 };
    const items: Word[] = this.uniqueItems(words);

    // 先按周取设备目录清单
    const weekNames = new Map<string, WeekList>();
    const weeks: string[] = [];
    for (let i = 0; i < items.length; i++) {
      const wk: string = mondayOf(items[i].date);
      if (weeks.indexOf(wk) < 0) {
        weeks.push(wk);
      }
    }
    for (let i = 0; i < weeks.length; i++) {
      weekNames.set(weeks[i], await this.listWeek(base, weeks[i]));
    }

    const pending: Word[] = [];
    const pendingExt: string[] = [];
    let missingLocal: number = 0;
    for (let i = 0; i < items.length; i++) {
      const w: Word = items[i];
      const wk: string = mondayOf(w.date);
      const fb: string = pronFileBase(w.en);
      let ext: string = '';
      if (this.hasLocal(fb + '.mp3')) {
        ext = 'mp3';
      } else if (this.hasLocal(fb + '.wav')) {
        ext = 'wav';
      }
      if (ext.length === 0) {
        missingLocal++;
        continue;
      }
      const wl = weekNames.get(wk);
      if (wl !== undefined && wl.ok && wl.names.has(fb + '.' + ext)) {
        stats.skipped++;
        continue;
      }
      pending.push(w);
      pendingExt.push(ext);
    }

    stats.noAudio = missingLocal;
    stats.total = pending.length;
    if (missingLocal > 0) {
      onProgress({ index: 0, total: pending.length, word: '', msg: '有 ' + missingLocal + ' 个词没有音频（已跳过，不影响其它词）' });
    }
    if (pending.length === 0) {
      return stats;
    }

    for (let i = 0; i < pending.length; i++) {
      const w: Word = pending[i];
      const ext: string = pendingExt[i];
      const wk: string = mondayOf(w.date);
      const fb: string = pronFileBase(w.en);
      const fname: string = fb + '.' + ext;
      const wl = weekNames.get(wk);
      if (wl !== undefined && !wl.ok) {
        stats.failed++;
        onProgress({ index: i + 1, total: pending.length, word: w.en, msg: '设备无响应，跳过' });
        continue;
      }
      try {
        const data: Uint8Array = this.readLocal(fname);
        await this.uploadOne(base, AUDIO_ROOT + '/' + wk + '/' + fname, fname, data);
        if (wl !== undefined) {
          wl.names.add(fname);
        }
        stats.uploaded++;
        onProgress({
          index: i + 1, total: pending.length, word: w.en,
          msg: '已上传 ' + wk + '/' + fname + ' (' + Math.round(data.length / 1024) + 'KB)'
        });
      } catch (e) {
        stats.failed++;
        const err = e as Error;
        onProgress({
          index: i + 1, total: pending.length, word: w.en,
          msg: '上传失败：' + (err.message === undefined ? '未知' : err.message)
        });
      }
    }
    return stats;
  }

  /** 只测一个词：下载 + 上传到它的周文件夹 */
  async testOne(base: string, word: Word): Promise<string> {
    const week: string = mondayOf(word.date);
    const blob = await this.ensureBytes(word.en);
    const fbase: string = pronFileBase(word.en);
    const fname: string = fbase + '.' + blob.ext;
    await this.uploadOne(base, AUDIO_ROOT + '/' + week + '/' + fname, fname, blob.data);
    return week + '/' + fname + ' ' + Math.round(blob.data.length / 1024) + 'KB';
  }
}
