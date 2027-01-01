import { common } from '@kit.AbilityKit';
import { buffer } from '@kit.ArkTS';

export interface DictItem {
  p?: string;
  t?: string;
  x?: string;
  g?: string;
  c?: number;
  o?: number;
  b?: number;
  f?: number;
  s?: string;
}

export interface DictHit {
  ph: string;
  meanings: string[];
  /** 实际命中的词条（原词或词形还原后的原形）。 */
  lemma: string;
}

/** 编辑距离（Damerau-Levenshtein，相邻字母颠倒算 1 次），超过 maxD 直接剪枝。 */
function editDistance(a: string, b: string, maxD: number): number {
  const la: number = a.length;
  const lb: number = b.length;
  if (Math.abs(la - lb) > maxD) {
    return maxD + 1;
  }
  let prev2: number[] = [];
  let prev: number[] = [];
  for (let j = 0; j <= lb; j++) {
    prev.push(j);
  }
  for (let i = 1; i <= la; i++) {
    const cur: number[] = [i];
    let rowMin: number = i;
    const ca: string = a.charAt(i - 1);
    for (let j = 1; j <= lb; j++) {
      const cb: string = b.charAt(j - 1);
      const cost: number = ca === cb ? 0 : 1;
      let v: number = prev[j - 1] + cost;
      const ins: number = cur[j - 1] + 1;
      const del: number = prev[j] + 1;
      if (ins < v) {
        v = ins;
      }
      if (del < v) {
        v = del;
      }
      if (i > 1 && j > 1 && ca === b.charAt(j - 2) && a.charAt(i - 2) === cb) {
        const tr: number = prev2[j - 2] + 1;
        if (tr < v) {
          v = tr;
        }
      }
      cur.push(v);
      if (v < rowMin) {
        rowMin = v;
      }
    }
    if (rowMin > maxD) {
      return maxD + 1;
    }
    prev2 = prev;
    prev = cur;
  }
  return prev[lb];
}

/**
 * 内置离线词库（ECDICT 裁剪版，MIT）。
 * dict.json 形如：{"apple":{"p":"ˈæpl","t":"n. 苹果\nn. 苹果树"}}
 * 首次查词时才加载，避免拖慢启动。
 */
export class LocalDict {
  private data: Record<string, DictItem> | null = null;
  private tried: boolean = false;
  private keysList: string[] | null = null;
  private caps: Record<string, string> | null = null;

  private ensure(ctx: common.UIAbilityContext): void {
    if (this.tried) {
      return;
    }
    this.tried = true;
    try {
      const bytes = ctx.resourceManager.getRawFileContentSync('dict.json');
      const text: string = buffer.from(bytes).toString('utf-8');
      this.data = JSON.parse(text) as Record<string, DictItem>;
    } catch (e) {
      this.data = null;
    }
    try {
      const cbytes = ctx.resourceManager.getRawFileContentSync('caps.json');
      const ctext: string = buffer.from(cbytes).toString('utf-8');
      this.caps = JSON.parse(ctext) as Record<string, string>;
    } catch (e) {
      this.caps = null;
    }
  }

  isReady(): boolean {
    return this.data !== null;
  }

  /** 预热：提前把 dict.json 读进内存。 */
  warmUp(ctx: common.UIAbilityContext): void {
    this.ensure(ctx);
  }

  /**
   * 规范化单词大小写：默认把首字母小写，专有名词/缩写按词典原始大写保留。
   * 短语、带空格或非常规字符的原样返回。
   */
  normalizeWord(ctx: common.UIAbilityContext, word: string): string {
    this.ensure(ctx);
    const t: string = word.trim();
    if (t.length === 0) {
      return '';
    }
    const m = t.match(/^[A-Za-z][A-Za-z'\-]*$/);
    if (m === null) {
      return t;
    }
    const low: string = t.toLowerCase();
    if (this.caps !== null) {
      const c: string | undefined = this.caps[low];
      if (c !== undefined && c.length > 0) {
        return c;
      }
    }
    if (t === low) {
      return t;
    }
    if (t === t.toUpperCase()) {
      return low;
    }
    const rest: string = t.substring(1);
    if (rest !== rest.toLowerCase()) {
      return t;
    }
    const first: string = t.charAt(0);
    if (first === first.toUpperCase()) {
      return first.toLowerCase() + rest;
    }
    return t;
  }

  /** 简单词形还原：apples / studied / running ... */
  private candidates(w: string): string[] {
    const out: string[] = [];
    if (w.length > 3 && w.endsWith('ies')) {
      out.push(w.substring(0, w.length - 3) + 'y');
    }
    if (w.length > 3 && w.endsWith('ied')) {
      out.push(w.substring(0, w.length - 3) + 'y');
    }
    if (w.length > 2 && w.endsWith('es')) {
      out.push(w.substring(0, w.length - 2));
    }
    if (w.length > 1 && w.endsWith('s')) {
      out.push(w.substring(0, w.length - 1));
    }
    if (w.length > 3 && w.endsWith('ing')) {
      out.push(w.substring(0, w.length - 3));
      out.push(w.substring(0, w.length - 3) + 'e');
    }
    if (w.length > 2 && w.endsWith('ed')) {
      out.push(w.substring(0, w.length - 2));
      out.push(w.substring(0, w.length - 1));
    }
    if (w.length > 2 && w.endsWith('er')) {
      out.push(w.substring(0, w.length - 2));
    }
    if (w.length > 3 && w.endsWith('est')) {
      out.push(w.substring(0, w.length - 3));
    }
    if (w.length > 2 && w.endsWith('ly')) {
      out.push(w.substring(0, w.length - 2));
    }
    return out;
  }

  private toHit(item: DictItem, lemma: string): DictHit | null {
    const ph: string = item.p === undefined ? '' : item.p;
    const raw: string = item.t === undefined ? '' : item.t;
    const meanings: string[] = [];
    const lines: string[] = raw.split('\n');
    for (let i = 0; i < lines.length; i++) {
      const s = lines[i].trim();
      if (s.length > 0) {
        meanings.push(s);
      }
    }
    if (meanings.length === 0) {
      return null;
    }
    const hit: DictHit = { ph: ph, meanings: meanings, lemma: lemma };
    return hit;
  }

  /** 只查原词本身，不做词形还原（用于拼写复核）。 */
  exactHit(ctx: common.UIAbilityContext, word: string): DictHit | null {
    this.ensure(ctx);
    if (this.data === null) {
      return null;
    }
    const w = word.trim().toLowerCase();
    if (w.length === 0) {
      return null;
    }
    const item: DictItem | undefined = this.data[w];
    if (item === undefined) {
      return null;
    }
    return this.toHit(item, w);
  }

  /** 词形还原命中（apples / studied / running ...）。 */
  lemmaHit(ctx: common.UIAbilityContext, word: string): DictHit | null {
    this.ensure(ctx);
    if (this.data === null) {
      return null;
    }
    const w = word.trim().toLowerCase();
    if (w.length === 0) {
      return null;
    }
    const cands: string[] = this.candidates(w);
    for (let i = 0; i < cands.length; i++) {
      const c: DictItem | undefined = this.data[cands[i]];
      if (c !== undefined) {
        const hit = this.toHit(c, cands[i]);
        if (hit !== null) {
          return hit;
        }
      }
    }
    return null;
  }

  lookup(ctx: common.UIAbilityContext, word: string): DictHit | null {
    const exact = this.exactHit(ctx, word);
    if (exact !== null) {
      return exact;
    }
    return this.lemmaHit(ctx, word);
  }

  /** 拼写建议：在离线词库里找编辑距离最近的词（按常用度排序）。 */
  suggest(ctx: common.UIAbilityContext, word: string, limit: number): string[] {
    this.ensure(ctx);
    const data = this.data;
    if (data === null) {
      return [];
    }
    const w = word.trim().toLowerCase();
    if (w.length < 2 || w.indexOf(' ') >= 0) {
      return [];
    }
    if (this.keysList === null) {
      this.keysList = Object.keys(data);
    }
    const keys: string[] = this.keysList;
    const maxD: number = w.length <= 4 ? 1 : 2;
    const hits: string[] = [];
    const dists: number[] = [];
    for (let i = 0; i < keys.length; i++) {
      const k = keys[i];
      if (k.length < 2 || Math.abs(k.length - w.length) > maxD) {
        continue;
      }
      // 首位字母不同且长度很短时几乎无关，跳过以减少噪声
      if (k.charAt(0) !== w.charAt(0) && w.length <= 4) {
        continue;
      }
      const d = editDistance(w, k, maxD);
      if (d <= maxD) {
        hits.push(k);
        dists.push(d);
      }
    }
    const idx: number[] = [];
    for (let i = 0; i < hits.length; i++) {
      idx.push(i);
    }
    idx.sort((a: number, b: number): number => {
      if (dists[a] !== dists[b]) {
        return dists[a] - dists[b];
      }
      const ia: DictItem | undefined = data[hits[a]];
      const ib: DictItem | undefined = data[hits[b]];
      const oa: number = (ia !== undefined && ia.o === 1) ? 0 : 1;
      const ob: number = (ib !== undefined && ib.o === 1) ? 0 : 1;
      if (oa !== ob) {
        return oa - ob;
      }
      const rankOf = (item: DictItem | undefined): number => {
        if (item === undefined) {
          return 999999;
        }
        const bnc: number = item.b === undefined || item.b <= 0 ? 999999 : item.b;
        const frq: number = item.f === undefined || item.f <= 0 ? 999999 : item.f;
        return bnc < frq ? bnc : frq;
      };
      const ra: number = rankOf(ia);
      const rb: number = rankOf(ib);
      if (ra !== rb) {
        return ra - rb;
      }
      return hits[a] < hits[b] ? -1 : (hits[a] > hits[b] ? 1 : 0);
    });
    const out: string[] = [];
    for (let i = 0; i < idx.length && out.length < limit; i++) {
      out.push(hits[idx[i]]);
    }
    return out;
  }
}
