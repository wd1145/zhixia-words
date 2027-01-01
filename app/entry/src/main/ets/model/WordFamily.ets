import { common } from '@kit.AbilityKit';
import { DictHit, LocalDict } from './LocalDict';

export interface MeaningCand {
  text: string;
  pos: string;
}

/** 查词时整理出的词性转化/同根派生词。 */
export interface RelatedWord {
  en: string;
  ph: string;
  pos: string;
  meanings: string[];
}

export interface SpellResult {
  /** exact：本地词库原词命中；lemma：词形变化命中；unknown：未收录 */
  state: string;
  lemma: string;
  suggestions: string[];
}

const POS_TOKENS: string[] = ['n', 'v', 'vt', 'vi', 'a', 'adj', 'ad', 'adv', 'r',
  'prep', 'conj', 'pron', 'num', 'int', 'interj', 'art', 'aux', 'det', 'abbr', 'pl'];

export function normalizePosToken(raw: string): string {
  const p: string = raw.toLowerCase();
  if (p === 'a' || p === 'adj') {
    return 'adj.';
  }
  if (p === 'ad' || p === 'adv' || p === 'r') {
    return 'adv.';
  }
  if (p === 'v' || p === 'vt' || p === 'vi') {
    return 'v.';
  }
  if (p === 'n') {
    return 'n.';
  }
  if (p === 'prep') {
    return 'prep.';
  }
  if (p === 'conj') {
    return 'conj.';
  }
  if (p === 'pron') {
    return 'pron.';
  }
  if (p === 'num') {
    return 'num.';
  }
  if (p === 'int' || p === 'interj') {
    return 'int.';
  }
  if (p === 'art') {
    return 'art.';
  }
  if (p === 'aux') {
    return 'aux.';
  }
  if (p === 'det') {
    return 'det.';
  }
  return p + '.';
}

/** 从释义行里提取词性标签（去重、按出现顺序）。 */
export function meaningPosTags(list: string[]): string[] {
  const out: string[] = [];
  for (let i = 0; i < list.length; i++) {
    const m = list[i].match(/^([a-zA-Z]{1,6})\.\s*/);
    if (m === null) {
      continue;
    }
    const raw: string = m[1].toLowerCase();
    if (POS_TOKENS.indexOf(raw) < 0) {
      continue;
    }
    const tag: string = normalizePosToken(raw);
    if (out.indexOf(tag) < 0) {
      out.push(tag);
    }
  }
  return out;
}

/** 把释义拆成可单独点选的候选项（与词库页原有拆分规则一致）。 */
export function splitMeaningCands(list: string[]): MeaningCand[] {
  const seen = new Set<string>();
  const out: MeaningCand[] = [];
  const punct: string[] = ['；', ';', '，', ',', '、', '。', ' '];
  const push = (raw: string, pos: string): void => {
    let t: string = raw.trim();
    let changed = true;
    while (changed && t.length > 0) {
      changed = false;
      for (let p = 0; p < punct.length; p++) {
        if (t.startsWith(punct[p])) {
          t = t.substring(punct[p].length).trim();
          changed = true;
        }
      }
    }
    changed = true;
    while (changed && t.length > 0) {
      changed = false;
      for (let p = 0; p < punct.length; p++) {
        if (t.endsWith(punct[p])) {
          t = t.substring(0, t.length - punct[p].length).trim();
          changed = true;
        }
      }
    }
    if (t.length === 0) {
      return;
    }
    const key: string = t.toLowerCase();
    if (seen.has(key)) {
      return;
    }
    seen.add(key);
    out.push({ text: t, pos: pos });
  };

  for (let i = 0; i < list.length; i++) {
    const segs: string[] = list[i].split(/[；;]/);
    for (let k = 0; k < segs.length; k++) {
      let seg: string = segs[k].trim();
      if (seg.length === 0) {
        continue;
      }
      let pos: string = '';
      const m = seg.match(/^([a-zA-Z]{1,5})\.\s*/);
      if (m !== null) {
        pos = m[1].toLowerCase() + '.';
        seg = seg.substring(m[0].length).trim();
      }
      const subs: string[] = seg.split(/[，,、]/);
      for (let t = 0; t < subs.length; t++) {
        push(subs[t], pos);
      }
    }
  }
  return out;
}

/** 按词性分组合并选中的义项：同词性只在组首显示一次。 */
export function buildMeaningText(cands: string[], poss: string[], sel: boolean[]): string {
  const order: string[] = [];
  const buckets = new Map<string, string[]>();
  for (let i = 0; i < cands.length; i++) {
    if (i >= sel.length || !sel[i]) {
      continue;
    }
    const pos: string = (i < poss.length) ? poss[i] : '';
    if (!buckets.has(pos)) {
      buckets.set(pos, []);
      order.push(pos);
    }
    const b = buckets.get(pos);
    if (b !== undefined) {
      b.push(cands[i]);
    }
  }
  const out: string[] = [];
  for (let i = 0; i < order.length; i++) {
    const pos: string = order[i];
    const items = buckets.get(pos);
    if (items === undefined || items.length === 0) {
      continue;
    }
    const body: string = items.join('；');
    out.push(pos.length > 0 ? (pos + ' ' + body) : body);
  }
  return out.join('；');
}

const IRREGULAR_FORWARD: Record<string, string[]> = {
  'strong': ['strength'],
  'high': ['height'],
  'wide': ['width', 'widen'],
  'long': ['length'],
  'deep': ['depth', 'deepen'],
  'broad': ['breadth', 'broaden'],
  'true': ['truth'],
  'young': ['youth'],
  'live': ['life', 'living'],
  'die': ['death', 'dying'],
  'succeed': ['success', 'successful', 'successfully'],
  'explain': ['explanation'],
  'decide': ['decision'],
  'describe': ['description'],
  'apply': ['application', 'applicant'],
  'vary': ['variety', 'various', 'variable', 'variation'],
  'able': ['ability'],
  'possible': ['possibility'],
  'produce': ['production', 'product', 'productive']
};

const IRREGULAR_BACK: Record<string, string> = {
  'strength': 'strong',
  'height': 'high',
  'width': 'wide',
  'length': 'long',
  'depth': 'deep',
  'breadth': 'broad',
  'truth': 'true',
  'youth': 'young',
  'life': 'live',
  'death': 'die',
  'success': 'succeed',
  'explanation': 'explain',
  'decision': 'decide',
  'description': 'describe',
  'application': 'apply',
  'applicant': 'apply',
  'variety': 'vary',
  'various': 'vary',
  'ability': 'able',
  'possibility': 'possible',
  'production': 'produce',
  'product': 'produce'
};

function isVowelChar(c: string): boolean {
  return 'aeiou'.indexOf(c) >= 0;
}

function isCvcEnd(w: string): boolean {
  const n: number = w.length;
  if (n < 3) {
    return false;
  }
  const a: string = w.charAt(n - 3);
  const b: string = w.charAt(n - 2);
  const c: string = w.charAt(n - 1);
  if (isVowelChar(a) || !isVowelChar(b) || isVowelChar(c)) {
    return false;
  }
  return 'wxy'.indexOf(c) < 0;
}

function isDoubleEnd(w: string): boolean {
  const n: number = w.length;
  if (n < 3) {
    return false;
  }
  const c: string = w.charAt(n - 1);
  return w.charAt(n - 2) === c && !isVowelChar(c);
}

/** 从派生词反推可能的原形/词根。 */
function rootCandidates(w: string): string[] {
  const out: string[] = [];
  const add = (s: string, minLen: number): void => {
    if (s.length >= minLen && s !== w && out.indexOf(s) < 0) {
      out.push(s);
    }
  };

  const irr: string | undefined = IRREGULAR_BACK[w];
  if (irr !== undefined) {
    add(irr, 3);
  }

  if (w.endsWith('ments')) {
    add(w.substring(0, w.length - 5), 3);
  }
  if (w.endsWith('ment')) {
    add(w.substring(0, w.length - 4), 3);
  }
  if (w.endsWith('nesses')) {
    add(w.substring(0, w.length - 6), 4);
  }
  if (w.endsWith('ness')) {
    add(w.substring(0, w.length - 4), 4);
  }
  if (w.endsWith('ation')) {
    const b: string = w.substring(0, w.length - 5);
    add(b, 3);
    add(b + 'ate', 5);
    add(b + 'e', 4);
  } else if (w.endsWith('tion')) {
    const b: string = w.substring(0, w.length - 4);
    add(b, 4);
    add(b + 'e', 5);
  } else if (w.endsWith('sion')) {
    const b: string = w.substring(0, w.length - 4);
    add(b, 4);
    add(b + 'de', 6);
    add(b + 'd', 5);
    add(b + 'e', 5);
    add(b + 't', 5);
  } else if (w.endsWith('ion')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 4);
    add(b + 'e', 5);
  }

  if (w.endsWith('able')) {
    add(w.substring(0, w.length - 4), 4);
  } else if (w.endsWith('ible')) {
    add(w.substring(0, w.length - 4), 4);
  }
  if (w.endsWith('ance') || w.endsWith('ence')) {
    const b: string = w.substring(0, w.length - 4);
    add(b, 4);
    add(b + 'e', 5);
    add(b + 'ate', 6);
    add(b + 'ant', 6);
    add(b + 'ent', 6);
  }

  if (w.endsWith('ally')) {
    const b: string = w.substring(0, w.length - 4);
    add(b, 4);
    add(b + 'al', 5);
  }
  if (w.endsWith('ily')) {
    add(w.substring(0, w.length - 3) + 'y', 4);
  }
  if (w.endsWith('ly')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 4);
    add(b + 'e', 4);
    add(b + 'le', 4);
  }

  if (w.endsWith('ier')) {
    add(w.substring(0, w.length - 3) + 'y', 4);
  }
  if (w.endsWith('er')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 4);
    add(b + 'e', 4);
  }
  if (w.endsWith('or')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 4);
    add(b + 'e', 4);
  }

  if (w.endsWith('ying')) {
    add(w.substring(0, w.length - 4) + 'ie', 4);
  }
  if (w.endsWith('ing')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 4);
    add(b + 'e', 4);
    if (isDoubleEnd(b)) {
      add(b.substring(0, b.length - 1), 3);
    }
  }
  if (w.endsWith('ied')) {
    add(w.substring(0, w.length - 3) + 'y', 4);
  }
  if (w.endsWith('ed')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 4);
    add(b + 'e', 4);
    if (isDoubleEnd(b)) {
      add(b.substring(0, b.length - 1), 3);
    }
  }
  if (w.endsWith('ies')) {
    add(w.substring(0, w.length - 3) + 'y', 4);
  } else if (w.endsWith('es')) {
    add(w.substring(0, w.length - 2), 3);
  }
  if (w.endsWith('s') && !w.endsWith('ss')) {
    add(w.substring(0, w.length - 1), 4);
  }

  if (w.endsWith('ive')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 4);
    add(b + 'e', 4);
  }
  if (w.endsWith('ious')) {
    const b: string = w.substring(0, w.length - 4);
    add(b, 5);
    add(b + 'e', 6);
  } else if (w.endsWith('ous')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 5);
    add(b + 'e', 5);
  }
  if (w.endsWith('ful')) {
    add(w.substring(0, w.length - 3), 4);
  }
  if (w.endsWith('less')) {
    add(w.substring(0, w.length - 4), 4);
  }
  if (w.endsWith('ist')) {
    add(w.substring(0, w.length - 3), 4);
  }
  if (w.endsWith('ism')) {
    add(w.substring(0, w.length - 3), 4);
  }
  if (w.endsWith('ical')) {
    const b: string = w.substring(0, w.length - 4);
    add(b, 5);
    add(b + 'e', 5);
    add(b + 'y', 5);
  } else if (w.endsWith('ic')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 4);
    add(b + 'e', 4);
    add(b + 'y', 5);
  }
  if (w.endsWith('al')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 5);
    add(b + 'e', 5);
  }
  if (w.endsWith('ity')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 5);
    add(b + 'e', 5);
  }
  if (w.endsWith('ant') || w.endsWith('ent')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 4);
    add(b + 'e', 4);
  }
  if (w.endsWith('en')) {
    const b: string = w.substring(0, w.length - 2);
    add(b, 4);
    add(b + 'e', 4);
  }
  if (w.endsWith('ure')) {
    const b: string = w.substring(0, w.length - 3);
    add(b, 4);
    add(b + 'e', 5);
  }
  if (w.endsWith('y')) {
    const b: string = w.substring(0, w.length - 1);
    add(b, 4);
    add(b + 'e', 5);
  }
  return out;
}

/** 从词根正向生成常见词性转化候选（是否真实存在交给词典判断）。 */
function generateVariants(root: string): string[] {
  const out: string[] = [];
  const seen = new Set<string>();
  const add = (s: string): void => {
    if (s.length >= 2 && !seen.has(s)) {
      seen.add(s);
      out.push(s);
    }
  };

  const last: string = root.charAt(root.length - 1);
  const endsE: boolean = last === 'e' && root.length > 2;
  const endsY: boolean = last === 'y' && root.length > 2;
  const stemE: string = endsE ? root.substring(0, root.length - 1) : root;
  const stemY: string = endsY ? root.substring(0, root.length - 1) : root;
  const sibilant: boolean = root.endsWith('s') || root.endsWith('x') || root.endsWith('z') ||
    root.endsWith('ch') || root.endsWith('sh');

  add(sibilant ? root + 'es' : root + 's');
  if (endsY) {
    add(stemY + 'ies');
  }
  add(root + 'ed');
  if (endsE) {
    add(stemE + 'ed');
  }
  if (endsY) {
    add(stemY + 'ied');
  }
  add(root + 'ing');
  if (endsE) {
    add(stemE + 'ing');
  }
  if (endsY) {
    add(stemY + 'ying');
  }
  if (!endsE && !endsY && isCvcEnd(root)) {
    const dbl: string = root + last;
    add(dbl + 'ing');
    add(dbl + 'ed');
    add(dbl + 'er');
    add(dbl + 'est');
  }

  add(root + 'er');
  add(root + 'est');
  if (endsE) {
    add(stemE + 'er');
    add(stemE + 'est');
  }
  if (endsY) {
    add(stemY + 'ier');
    add(stemY + 'iest');
  }

  if (root.endsWith('le')) {
    add(root.substring(0, root.length - 2) + 'ly');
  } else if (endsY) {
    add(stemY + 'ily');
  } else {
    add(root + 'ly');
  }

  add(root + 'ment');
  add(stemE + 'ment');
  add(root + 'ness');
  add(stemE + 'ness');
  if (endsY) {
    add(stemY + 'iness');
  }
  if (root.endsWith('ble')) {
    add(root.substring(0, root.length - 3) + 'bility');
  }
  add(root + 'ity');
  add(stemE + 'ity');
  add(root + 'tion');
  add(root + 'ation');
  add(stemE + 'ation');
  add(root + 'sion');
  add(root + 'ion');
  add(stemE + 'ion');
  add(root + 'ance');
  add(root + 'ence');
  add(stemE + 'ance');
  add(stemE + 'ence');

  add(root + 'al');
  add(stemE + 'al');
  add(root + 'ial');
  add(root + 'ic');
  add(root + 'ical');
  add(root + 'ive');
  add(stemE + 'ive');
  add(root + 'ous');
  add(root + 'ious');
  add(root + 'ful');
  add(root + 'less');
  add(root + 'able');
  add(stemE + 'able');
  add(root + 'ible');
  add(stemE + 'ible');
  add(root + 'ant');
  add(root + 'ent');
  add(root + 'ary');
  add(root + 'ory');
  add(root + 'ish');
  add(root + 'y');
  if (endsY) {
    add(stemY + 'iful');
  }

  add(root + 'ize');
  add(stemE + 'ize');
  add(root + 'ify');
  add(stemE + 'ify');
  add(root + 'en');
  add(stemE + 'en');
  add(root + 'ate');
  add(stemE + 'ate');
  if (root.endsWith('ate') && root.length > 4) {
    const stemAte: string = root.substring(0, root.length - 3);
    add(stemAte + 'ant');
    add(stemAte + 'ance');
    add(stemAte + 'ation');
    add(stemAte + 'ative');
    add(stemAte + 'or');
  }

  add(root + 'ist');
  add(root + 'ism');
  add(root + 'ship');
  add(root + 'hood');
  add(root + 'dom');
  add(root + 'tor');
  add(root + 'or');
  add(stemE + 'or');
  add(root + 'ure');

  const irr: string[] | undefined = IRREGULAR_FORWARD[root];
  if (irr !== undefined) {
    for (let i = 0; i < irr.length; i++) {
      add(irr[i]);
    }
  }
  return out;
}

function hasNewPos(base: string[], cand: string[]): boolean {
  for (let i = 0; i < cand.length; i++) {
    if (base.indexOf(cand[i]) < 0) {
      return true;
    }
  }
  return false;
}

function isInflectionOf(cand: string, root: string): boolean {
  const last: string = root.charAt(root.length - 1);
  const stemE: string = last === 'e' && root.length > 2 ? root.substring(0, root.length - 1) : root;
  const stemY: string = last === 'y' && root.length > 2 ? root.substring(0, root.length - 1) : root;
  const list: string[] = [
    root + 's', root + 'es', root + 'ed', root + 'ing', root + 'er', root + 'est',
    stemE + 'ed', stemE + 'ing', stemE + 'er', stemE + 'est',
    stemY + 'ies', stemY + 'ied', stemY + 'ying', stemY + 'ier', stemY + 'iest', stemY + 'ily'
  ];
  if (isCvcEnd(root)) {
    const dbl: string = root + last;
    list.push(dbl + 'ing');
    list.push(dbl + 'ed');
    list.push(dbl + 'er');
    list.push(dbl + 'est');
  }
  return list.indexOf(cand) >= 0;
}

export class WordFamily {
  /** 拼写复核：本地词库原词 / 词形命中视为正确，否则给出编辑距离候选。 */
  static checkSpell(dict: LocalDict, ctx: common.UIAbilityContext, word: string): SpellResult {
    const w: string = word.trim().toLowerCase();
    const res: SpellResult = { state: 'unknown', lemma: '', suggestions: [] };
    if (w.length === 0) {
      return res;
    }
    const exact: DictHit | null = dict.exactHit(ctx, w);
    if (exact !== null) {
      res.state = 'exact';
      res.lemma = w;
      return res;
    }
    const lem: DictHit | null = dict.lemmaHit(ctx, w);
    if (lem !== null) {
      res.state = 'lemma';
      res.lemma = lem.lemma;
      return res;
    }
    const m = w.match(/^[a-z][a-z'-]*$/);
    if (m !== null) {
      res.suggestions = dict.suggest(ctx, w, 5);
    }
    return res;
  }

  /** 本地整理同根派生词（自动跳过与词根词性相同的词形变化）。 */
  static deriveLocal(dict: LocalDict, ctx: common.UIAbilityContext, input: string): RelatedWord[] {
    const w: string = input.trim().toLowerCase();
    const out: RelatedWord[] = [];
    if (w.length < 2 || w.indexOf(' ') >= 0) {
      return out;
    }
    const seen = new Set<string>();
    seen.add(w);

    const roots: string[] = [w];
    const rc: string[] = rootCandidates(w);
    for (let i = 0; i < rc.length; i++) {
      if (roots.indexOf(rc[i]) < 0 && dict.exactHit(ctx, rc[i]) !== null) {
        roots.push(rc[i]);
      }
    }

    for (let ri = 0; ri < roots.length; ri++) {
      const root: string = roots[ri];
      const rootHit: DictHit | null = dict.exactHit(ctx, root);
      if (rootHit === null) {
        continue;
      }
      const rootTags: string[] = meaningPosTags(rootHit.meanings);
      const rootPrimary: string = rootTags.length > 0 ? rootTags[0] : '';
      if (root !== w && !seen.has(root)) {
        seen.add(root);
        const rw: RelatedWord = {
          en: root,
          ph: rootHit.ph,
          pos: rootTags.join('/'),
          meanings: rootHit.meanings
        };
        out.push(rw);
      }
      const vars: string[] = generateVariants(root);
      for (let vi = 0; vi < vars.length; vi++) {
        const cand: string = vars[vi];
        if (seen.has(cand)) {
          continue;
        }
        const hit: DictHit | null = dict.exactHit(ctx, cand);
        if (hit === null) {
          continue;
        }
        const cpos: string[] = meaningPosTags(hit.meanings);
        if (rootPrimary.length > 0) {
          if (cpos.length > 0) {
            if (!hasNewPos([rootPrimary], cpos)) {
              continue;
            }
          } else if (isInflectionOf(cand, root)) {
            continue;
          }
        }
        seen.add(cand);
        const rw: RelatedWord = {
          en: cand,
          ph: hit.ph,
          pos: cpos.join('/'),
          meanings: hit.meanings
        };
        out.push(rw);
        if (out.length >= 15) {
          return out;
        }
      }
    }
    return out;
  }
}
