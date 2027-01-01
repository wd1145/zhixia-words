import { common } from '@kit.AbilityKit';
import { promptAction } from '@kit.ArkUI';
import { Config } from '../model/Config';
import { DictApi } from '../net/DictApi';
import { LocalDict } from '../model/LocalDict';
import { WordStore } from '../model/WordStore';
import { Word, dateParts, dateStrOf, epochDayOfDate, mondayOf, sortWords, todayStr, weekCount, weekLabel, weekNoLabel } from '../model/Types';
import { MeaningCand, RelatedWord, WordFamily, buildMeaningText, meaningPosTags, splitMeaningCands } from '../model/WordFamily';

class WordRowItem {
  header: boolean;
  title: string;
  week: string;
  word: Word;

  constructor(header: boolean, title: string, week: string, word: Word) {
    this.header = header;
    this.title = title;
    this.week = week;
    this.word = word;
  }
}

@Component
export struct WordPage {
  @State words: Word[] = [];
  @State display: Word[] = [];
  @State rows: WordRowItem[] = [];
  @State weeks: string[] = [''];
  @State weekFilter: string = '';
  @State customWeeks: string[] = [];
  @State query: string = '';
  @State editorOpen: boolean = false;
  @State editing: boolean = false;
  @State fEn: string = '';
  @State fPh: string = '';
  @State fCn: string = '';
  @State cands: string[] = [];
  @State candPos: string[] = [];
  @State sel: boolean[] = [];
  @State fDate: string = '';
  @State delArmed: boolean = false;
  @State looking: boolean = false;
  @State spellState: string = '';
  @State spellLemma: string = '';
  @State spellSug: string[] = [];
  @State related: RelatedWord[] = [];
  @State relSel: boolean[] = [];
  @State relCands: string[][] = [];
  @State relCandPos: string[][] = [];
  @State relMeanSel: boolean[][] = [];
  @State relOpen: number = -1;
  @State relBusy: boolean = false;
  @State weekEditOpen: boolean = false;
  @State weekEditMon: string = '';
  @State weekChoices: string[] = [];
  @State weekConfirmOpen: boolean = false;
  @State pendMoved: number = 0;
  @State pendNewMon: string = '';
  @State pendNewSun: string = '';
  @State pendDelta: number = 0;
  // 同步页下载/合并后递增，词库页自动重新读取
  @StorageLink('wordsVersion') @Watch('onWordsVersion') wordsVer: number = 0;

  private store: WordStore = new WordStore();
  private dict: LocalDict = new LocalDict();
  private editKey: string = '';
  private apiKey: string = '';
  private lookupSeq: number = 0;

  aboutToAppear(): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    this.store.init(ctx);
    this.apiKey = Config.loadKey(ctx);
    this.customWeeks = this.store.loadWeeks();
    this.words = this.store.load();
    this.refresh();
  }

  onWordsVersion(): void {
    if (this.store.getPath().length === 0) {
      return;
    }
    this.words = this.store.load();
    this.refresh();
  }

  private toast(msg: string): void {
    promptAction.showToast({ message: msg, duration: 2000 });
  }

  private refresh(): void {
    const cur = mondayOf(todayStr());
    const set = new Set<string>();
    for (let i = 0; i < this.words.length; i++) {
      set.add(mondayOf(this.words[i].date));
    }
    for (let i = 0; i < this.customWeeks.length; i++) {
      set.add(this.customWeeks[i]);
    }
    set.add(cur);

    const sorted: string[] = [];
    set.forEach((v: string) => {
      sorted.push(v);
    });
    sorted.sort((a: string, b: string) => a < b ? 1 : (a > b ? -1 : 0));

    const chips: string[] = [''];
    for (let i = 0; i < sorted.length; i++) {
      chips.push(sorted[i]);
    }
    this.weeks = chips;
    this.weekChoices = sorted.slice().reverse();
    if (this.weekFilter !== '' && chips.indexOf(this.weekFilter) < 0) {
      this.weekFilter = '';
    }

    let base: Word[] = this.words;
    if (this.weekFilter !== '') {
      base = this.words.filter((w: Word) => mondayOf(w.date) === this.weekFilter);
    }
    const q = this.query.trim().toLowerCase();
    let list: Word[] = base;
    if (q.length > 0) {
      list = base.filter((w: Word) =>
        w.en.toLowerCase().indexOf(q) >= 0 || w.cn.toLowerCase().indexOf(q) >= 0);
    }

    const counts = new Map<string, number>();
    for (let i = 0; i < list.length; i++) {
      const mon = mondayOf(list[i].date);
      const c = counts.get(mon);
      counts.set(mon, c === undefined ? 1 : c + 1);
    }

    const rows: WordRowItem[] = [];
    let prev = '';
    for (let i = 0; i < list.length; i++) {
      const mon = mondayOf(list[i].date);
      if (mon !== prev) {
        const c = counts.get(mon);
        const title = weekNoLabel(mon, this.numberedWeeks()) + ' ' + weekLabel(mon) + ' · ' + (c === undefined ? 0 : c) + ' 词';
        rows.push(new WordRowItem(true, title, mon, list[i]));
        prev = mon;
      }
      rows.push(new WordRowItem(false, '', mon, list[i]));
    }

    this.display = list;
    this.rows = rows;
  }

  private removeWord(w: Word): void {
    const list = this.words.filter((item: Word) => item.en !== w.en);
    this.words = sortWords(list);
    this.store.save(this.words);
    this.refresh();
    const cur = AppStorage.get<number>('wordsVersion');
    AppStorage.setOrCreate<number>('wordsVersion', (cur === undefined ? 0 : cur) + 1);
    this.toast('已删除：' + w.en);
  }

  private numberedWeeks(): string[] {
    return this.weeks.filter((m: string) => m.length > 0 && this.weekHasWords(m));
  }

  private chipLabel(mon: string): string {
    if (mon === '') {
      return '全部';
    }
    if (mon === mondayOf(todayStr())) {
      return weekNoLabel(mon, this.numberedWeeks()) + ' 本周';
    }
    return weekNoLabel(mon, this.numberedWeeks()) + ' ' + weekLabel(mon);
  }

  private weekHasWords(mon: string): boolean {
    return this.weekWordCount(mon) > 0;
  }

  private weekWordCount(mon: string): number {
    let n: number = 0;
    for (let i = 0; i < this.words.length; i++) {
      if (mondayOf(this.words[i].date) === mon) {
        n++;
      }
    }
    return n;
  }

  private weekChoiceLabel(mon: string): string {
    const no: string = weekNoLabel(mon, this.numberedWeeks());
    const base: string = (no === '' ? '' : no + ' ') + weekLabel(mon);
    return mon === mondayOf(todayStr()) ? base + '（本周）' : base;
  }

  /** 在现有最晚周之后加一周（自动选中）。 */
  private addWeek(): void {
    let latest = mondayOf(todayStr());
    for (let i = 0; i < this.weeks.length; i++) {
      const w = this.weeks[i];
      if (w !== '' && w > latest) {
        latest = w;
      }
    }
    const next = dateStrOf(epochDayOfDate(latest) + 7);
    if (this.customWeeks.indexOf(next) < 0) {
      this.customWeeks.push(next);
      this.store.saveWeeks(this.customWeeks);
    }
    this.weekFilter = next;
    this.refresh();
    this.toast('已新增一周：' + weekLabel(next));
  }

  /** 打开「调整整周日期」：针对指定周 */
  private openWeekEditFor(week: string): void {
    if (week === '') {
      this.toast('先选一周');
      return;
    }
    this.weekEditMon = week;
    this.weekConfirmOpen = false;
    this.weekEditOpen = true;
  }

  private openWeekEdit(): void {
    this.openWeekEditFor(this.weekFilter);
  }

  /** 选定目标周并统计影响词数（不改数据） */
  private pickWeekTarget(newMon: string): void {
    const oldMon: string = this.weekEditMon;
    if (oldMon === '') {
      this.toast('先选一周');
      return;
    }
    if (newMon === oldMon) {
      this.toast('已经在 ' + weekLabel(newMon));
      return;
    }
    this.pendMoved = this.weekWordCount(oldMon);
    this.pendNewMon = newMon;
    this.pendNewSun = dateStrOf(epochDayOfDate(newMon) + 6);
    this.pendDelta = epochDayOfDate(newMon) - epochDayOfDate(oldMon);
    this.weekConfirmOpen = true;
  }

  /** 确认后才真正平移并保存 */
  private confirmWeekDate(): void {
    const oldMon: string = this.weekEditMon;
    const newMon: string = this.pendNewMon;
    if (oldMon === '' || newMon === '') {
      return;
    }
    const delta: number = this.pendDelta;
    let moved: number = 0;
    for (let i = 0; i < this.words.length; i++) {
      const w: Word = this.words[i];
      if (mondayOf(w.date) === oldMon) {
        w.date = dateStrOf(epochDayOfDate(w.date) + delta);
        moved++;
      }
    }
    const idx: number = this.customWeeks.indexOf(oldMon);
    if (idx >= 0) {
      this.customWeeks.splice(idx, 1);
      if (this.customWeeks.indexOf(newMon) < 0) {
        this.customWeeks.push(newMon);
      }
      this.store.saveWeeks(this.customWeeks);
    }
    this.store.save(sortWords(this.words));
    if (this.weekFilter !== '') {
      this.weekFilter = newMon;
    }
    this.weekEditOpen = false;
    this.weekConfirmOpen = false;
    this.refresh();
    const cur = AppStorage.get<number>('wordsVersion');
    AppStorage.setOrCreate<number>('wordsVersion', (cur === undefined ? 0 : cur) + 1);
    this.toast('已调整：' + newMon + ' 至 ' + this.pendNewSun + '（' + moved + ' 个词）');
  }

  private cancelWeekConfirm(): void {
    this.weekConfirmOpen = false;
  }

  private removeWeek(): void {
    const idx = this.customWeeks.indexOf(this.weekFilter);
    if (idx >= 0) {
      this.customWeeks.splice(idx, 1);
      this.store.saveWeeks(this.customWeeks);
    }
    this.weekFilter = '';
    this.refresh();
    this.toast('已删除这一周');
  }

  /** 在某一周的页面新增时，日期默认落到这一周。 */
  private defaultDate(): string {
    if (this.weekFilter === '') {
      return todayStr();
    }
    if (this.weekFilter === mondayOf(todayStr())) {
      return todayStr();
    }
    return this.weekFilter;
  }

  private openNew(): void {
    this.editing = false;
    this.editKey = '';
    this.fEn = '';
    this.fPh = '';
    this.fCn = '';
    this.fDate = this.defaultDate();
    this.delArmed = false;
    this.looking = false;
    this.resetSpell();
    this.resetRelated();
    this.editorOpen = true;
  }

  private openEdit(w: Word): void {
    this.editing = true;
    this.editKey = w.en;
    this.fEn = w.en;
    this.fPh = w.ph;
    this.fCn = w.cn;
    this.setCands([w.cn]);
    this.fDate = w.date;
    this.delArmed = false;
    this.looking = false;
    this.resetSpell();
    this.resetRelated();
    this.editorOpen = true;
  }

  /**
   * 把释义拆成「单个中文义项」候选，并记录各自的词性。
   * n. 后果，结果；adj. 重要的  ->  [后果 n.] [结果 n.] [重要的 adj.]
   */
  private setCands(list: string[]): void {
    const seen = new Set<string>();
    const arr: string[] = [];
    const poss: string[] = [];
    const push = (raw: string, pos: string): void => {
      let t: string = raw.trim();
      const punct: string[] = ['；', ';', '，', ',', '、', '。', ' '];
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
      arr.push(t);
      poss.push(pos);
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
    this.cands = arr;
    this.candPos = poss;
    this.sel = arr.map((): boolean => true);
    this.syncCn();
  }

  /** 选中项按词性分组拼回：同词性只在组首显示一次，如「n. 后果；结果；结局」 */
  private syncCn(): void {
    const order: string[] = [];
    const buckets = new Map<string, string[]>();
    for (let i = 0; i < this.cands.length; i++) {
      if (!this.sel[i]) {
        continue;
      }
      const pos: string = (i < this.candPos.length) ? this.candPos[i] : '';
      if (!buckets.has(pos)) {
        buckets.set(pos, []);
        order.push(pos);
      }
      const b = buckets.get(pos);
      if (b !== undefined) {
        b.push(this.cands[i]);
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
    this.fCn = out.join('；');
  }

  private resetSpell(): void {
    this.spellState = '';
    this.spellLemma = '';
    this.spellSug = [];
  }

  private resetRelated(): void {
    this.related = [];
    this.relSel = [];
    this.relCands = [];
    this.relCandPos = [];
    this.relMeanSel = [];
    this.relOpen = -1;
    this.relBusy = false;
  }

  private mergeSug(a: string[], b: string[], limit: number): string[] {
    const out: string[] = [];
    for (let i = 0; i < a.length && out.length < limit; i++) {
      const t: string = a[i].trim().toLowerCase();
      if (t.length > 0 && out.indexOf(t) < 0) {
        out.push(t);
      }
    }
    for (let i = 0; i < b.length && out.length < limit; i++) {
      const t: string = b[i].trim().toLowerCase();
      if (t.length > 0 && out.indexOf(t) < 0) {
        out.push(t);
      }
    }
    return out;
  }

  private useSpellSuggestion(s: string): void {
    this.fEn = s;
    this.autoLookup();
  }

  private applyRelated(list: RelatedWord[]): void {
    const existing = new Set<string>();
    for (let i = 0; i < this.words.length; i++) {
      existing.add(this.words[i].en.toLowerCase());
    }
    const arr: RelatedWord[] = [];
    const sel: boolean[] = [];
    const cands: string[][] = [];
    const poss: string[][] = [];
    const meanSel: boolean[][] = [];
    const seen = new Set<string>();
    for (let i = 0; i < list.length && arr.length < 12; i++) {
      const r: RelatedWord = list[i];
      const low: string = r.en.toLowerCase();
      if (low.length === 0 || seen.has(low) || existing.has(low)) {
        continue;
      }
      const mc: MeaningCand[] = splitMeaningCands(r.meanings);
      const ct: string[] = [];
      const cp: string[] = [];
      const ms: boolean[] = [];
      for (let k = 0; k < mc.length; k++) {
        ct.push(mc[k].text);
        cp.push(mc[k].pos);
        ms.push(true);
      }
      if (ct.length === 0) {
        const raw: string = r.meanings.length > 0 ? r.meanings.join('；').trim() : '';
        if (raw.length === 0) {
          continue;
        }
        ct.push(raw);
        cp.push('');
        ms.push(true);
      }
      seen.add(low);
      arr.push(r);
      sel.push(false);
      cands.push(ct);
      poss.push(cp);
      meanSel.push(ms);
    }
    this.related = arr;
    this.relSel = sel;
    this.relCands = cands;
    this.relCandPos = poss;
    this.relMeanSel = meanSel;
    this.relOpen = -1;
  }

  private async loadRelated(en: string, localRel: RelatedWord[], seq: number,
    ctx: common.UIAbilityContext, key: string): Promise<void> {
    let merged: RelatedWord[] = localRel.slice();
    if (key.length > 0) {
      this.relBusy = true;
      try {
        const forms = await DictApi.family(key, en);
        if (seq !== this.lookupSeq) {
          return;
        }
        const have = new Set<string>();
        have.add(en.toLowerCase());
        for (let i = 0; i < merged.length; i++) {
          have.add(merged[i].en.toLowerCase());
        }
        for (let i = 0; i < forms.length && merged.length < 12; i++) {
          const f = forms[i];
          const low: string = f.en.toLowerCase();
          if (have.has(low)) {
            continue;
          }
          have.add(low);
          const lh = this.dict.exactHit(ctx, f.en);
          if (lh !== null) {
            const rw: RelatedWord = {
              en: low,
              ph: lh.ph,
              pos: meaningPosTags(lh.meanings).join('/'),
              meanings: lh.meanings
            };
            merged.push(rw);
          } else {
            const rw: RelatedWord = { en: f.en, ph: f.ph, pos: f.pos, meanings: f.meanings };
            merged.push(rw);
          }
        }
      } catch (err) {
        // AI 派生失败时保留本地结果
      } finally {
        if (seq === this.lookupSeq) {
          this.relBusy = false;
        }
      }
      if (seq !== this.lookupSeq) {
        return;
      }
    }
    for (let i = 0; i < merged.length; i++) {
      const n: string = this.dict.normalizeWord(ctx, merged[i].en);
      if (n.length > 0) {
        merged[i].en = n;
      }
    }
    this.applyRelated(merged);
  }

  private async autoLookup(): Promise<void> {
    const ctx = getContext(this) as common.UIAbilityContext;
    const en: string = this.dict.normalizeWord(ctx, this.fEn);
    if (en.length === 0) {
      this.toast('先填写单词');
      return;
    }
    if (en !== this.fEn) {
      this.fEn = en;
    }
    const seq: number = ++this.lookupSeq;
    this.resetSpell();
    this.resetRelated();
    const key: string = Config.loadKey(ctx);

    const sp = WordFamily.checkSpell(this.dict, ctx, en);
    if (sp.state === 'exact' || sp.state === 'lemma') {
      const hit = this.dict.lookup(ctx, en);
      if (hit !== null) {
        if (hit.ph.length > 0) {
          this.fPh = hit.ph;
        }
        this.setCands(hit.meanings);
      }
      this.spellState = sp.state === 'exact' ? 'ok' : 'lemma';
      this.spellLemma = sp.lemma;
      this.toast(sp.state === 'exact' ? '拼写正确 · 本地词典命中' : '拼写正确（原形：' + sp.lemma + '）');
      const localRel: RelatedWord[] = WordFamily.deriveLocal(this.dict, ctx, en);
      await this.loadRelated(en, localRel, seq, ctx, key);
      return;
    }

    if (key.length === 0) {
      if (sp.suggestions.length > 0) {
        this.spellState = 'warn';
        this.spellSug = sp.suggestions;
        this.toast('本地词典未收录，拼写可能有误');
      } else {
        this.spellState = 'unknown';
        this.toast('本地词典未收录，且未配置 DeepSeek Key');
      }
      return;
    }

    this.spellSug = sp.suggestions.slice();
    this.looking = true;
    try {
      const e = await DictApi.lookup(key, en);
      if (seq !== this.lookupSeq) {
        return;
      }
      if (!e.spellingOk) {
        this.spellState = 'warn';
        this.spellSug = this.mergeSug(e.suggestions, sp.suggestions, 6);
        this.looking = false;
        this.toast('拼写可能有误，请点选更正的拼写');
        return;
      }
      this.spellState = 'aiok';
      if (e.ph.length > 0) {
        this.fPh = e.ph;
      }
      if (e.meanings.length > 0) {
        this.setCands(e.meanings);
      }
      this.looking = false;
      this.toast(e.meanings.length > 0 ? 'AI 查词完成（拼写已复核）' : '拼写正确，但未查到释义');
      const localRel: RelatedWord[] = WordFamily.deriveLocal(this.dict, ctx, en);
      await this.loadRelated(en, localRel, seq, ctx, key);
    } catch (err) {
      if (seq === this.lookupSeq) {
        this.looking = false;
        if (this.spellSug.length > 0) {
          this.spellState = 'warn';
          this.toast('AI 查词失败，已列出本地拼写候选');
        } else {
          this.spellState = 'unknown';
          this.toast('查词失败：' + (err as Error).message);
        }
      }
    }
  }

  private toggleRel(i: number): void {
    if (i < 0 || i >= this.relSel.length) {
      return;
    }
    const s: boolean[] = this.relSel.slice();
    s[i] = !s[i];
    this.relSel = s;
    if (s[i]) {
      this.relOpen = i;
    } else if (this.relOpen === i) {
      this.relOpen = -1;
    }
  }

  private isRelMeanSel(i: number, j: number): boolean {
    if (i < 0 || i >= this.relMeanSel.length) {
      return false;
    }
    const row: boolean[] = this.relMeanSel[i];
    if (j < 0 || j >= row.length) {
      return false;
    }
    return row[j];
  }

  private toggleRelMean(i: number, j: number): void {
    if (i < 0 || i >= this.relMeanSel.length) {
      return;
    }
    const row: boolean[] = this.relMeanSel[i].slice();
    if (j < 0 || j >= row.length) {
      return;
    }
    row[j] = !row[j];
    const all: boolean[][] = this.relMeanSel.slice();
    all[i] = row;
    this.relMeanSel = all;
  }

  private selectedRelCount(): number {
    let n = 0;
    for (let i = 0; i < this.relSel.length; i++) {
      if (this.relSel[i]) {
        n++;
      }
    }
    return n;
  }

  private pruneRelatedExisting(): void {
    const ex = new Set<string>();
    for (let i = 0; i < this.words.length; i++) {
      ex.add(this.words[i].en.toLowerCase());
    }
    const arr: RelatedWord[] = [];
    const sel: boolean[] = [];
    const cands: string[][] = [];
    const poss: string[][] = [];
    const meanSel: boolean[][] = [];
    for (let i = 0; i < this.related.length; i++) {
      if (ex.has(this.related[i].en.toLowerCase())) {
        continue;
      }
      arr.push(this.related[i]);
      sel.push(i < this.relSel.length ? this.relSel[i] : false);
      cands.push(i < this.relCands.length ? this.relCands[i] : []);
      poss.push(i < this.relCandPos.length ? this.relCandPos[i] : []);
      meanSel.push(i < this.relMeanSel.length ? this.relMeanSel[i] : []);
    }
    this.related = arr;
    this.relSel = sel;
    this.relCands = cands;
    this.relCandPos = poss;
    this.relMeanSel = meanSel;
    this.relOpen = -1;
  }

  private appendSelectedRelated(list: Word[], existing: Set<string>, mainLower: string,
    date: string): number {
    let added = 0;
    for (let i = 0; i < this.related.length; i++) {
      if (i >= this.relSel.length || !this.relSel[i]) {
        continue;
      }
      const r: RelatedWord = this.related[i];
      const low: string = r.en.toLowerCase();
      if (low === mainLower || existing.has(low)) {
        continue;
      }
      let cn = '';
      if (i < this.relCands.length) {
        const cp: string[] = i < this.relCandPos.length ? this.relCandPos[i] : [];
        const cm: boolean[] = i < this.relMeanSel.length ? this.relMeanSel[i] : [];
        cn = buildMeaningText(this.relCands[i], cp, cm);
      }
      if (cn.length === 0) {
        continue;
      }
      const nw: Word = {
        en: r.en,
        ph: r.ph,
        cn: cn,
        date: date,
        pass: 0,
        recent: 0
      };
      list.push(nw);
      existing.add(low);
      added++;
    }
    return added;
  }

  private addRelated(): void {
    const list: Word[] = this.words.slice();
    const existing = new Set<string>();
    for (let i = 0; i < list.length; i++) {
      existing.add(list[i].en.toLowerCase());
    }
    let date: string = this.fDate.trim();
    if (dateParts(date).length !== 3) {
      date = todayStr();
    }
    const added: number = this.appendSelectedRelated(list, existing, '', date);
    if (added === 0) {
      this.toast('请先勾选要加入的词，并保留至少一个释义');
      return;
    }
    this.words = sortWords(list);
    this.store.save(this.words);
    this.refresh();
    this.pruneRelatedExisting();
    this.toast('已加入 ' + added + ' 个词');
  }

  private async saveForm(): Promise<void> {
    const ctx = getContext(this) as common.UIAbilityContext;
    const en: string = this.dict.normalizeWord(ctx, this.fEn);
    if (en.length === 0) {
      this.toast('单词不能为空');
      return;
    }
    if (en !== this.fEn) {
      this.fEn = en;
    }
    let date = this.fDate.trim();
    if (date.length === 0) {
      date = todayStr();
    }
    if (dateParts(date).length !== 3) {
      this.toast('日期格式应为 yyyy-MM-dd');
      return;
    }

    const lower = en.toLowerCase();
    for (let i = 0; i < this.words.length; i++) {
      const w = this.words[i];
      if (w.en.toLowerCase() === lower && w.en !== this.editKey) {
        this.toast('已存在：' + en);
        return;
      }
    }

    let ph = this.fPh.trim();
    let cn = this.fCn.trim();
    // 释义为空时自动查词：先本地 ECDICT，查不到再用 AI
    if (cn.length === 0) {
      const local = this.dict.lookup(ctx, en);
      if (local !== null) {
        if (local.ph.length > 0) {
          ph = local.ph;
        }
        cn = local.meanings.join('；');
      } else {
        const key = Config.loadKey(ctx);
        if (key.length > 0) {
          this.looking = true;
          try {
            const e = await DictApi.lookup(key, en);
            if (e.ph.length > 0) {
              ph = e.ph;
            }
            if (e.meanings.length > 0) {
              cn = e.meanings.join('；');
            }
          } catch (err) {
            this.toast('自动查词失败，先保存空释义');
          } finally {
            this.looking = false;
          }
        }
      }
    }

    let pass = 0;
    let recent = 0;
    const list: Word[] = [];
    for (let i = 0; i < this.words.length; i++) {
      const w = this.words[i];
      if (this.editing && w.en === this.editKey) {
        pass = w.pass;
        recent = w.recent;
        continue;
      }
      list.push(w);
    }

    const nw: Word = {
      en: en,
      ph: ph,
      cn: cn,
      date: date,
      pass: pass,
      recent: recent
    };
    list.push(nw);

    const existing = new Set<string>();
    for (let i = 0; i < list.length; i++) {
      existing.add(list[i].en.toLowerCase());
    }
    const addedRel: number = this.appendSelectedRelated(list, existing, lower, date);

    this.words = sortWords(list);
    this.store.save(this.words);
    this.refresh();
    this.editorOpen = false;
    if (this.editing) {
      this.toast(addedRel > 0 ? ('已保存，并加入 ' + addedRel + ' 个派生词') : '已保存');
    } else {
      this.toast(addedRel > 0 ? ('已添加，并加入 ' + addedRel + ' 个派生词') : '已添加');
    }
  }

  private deleteWord(): void {
    if (!this.delArmed) {
      this.delArmed = true;
      this.toast('再点一次删除');
      return;
    }
    const list = this.words.filter((w: Word) => w.en !== this.editKey);
    this.words = sortWords(list);
    this.store.save(this.words);
    this.refresh();
    this.editorOpen = false;
    this.toast('已删除');
  }

  @Builder
  weekHeader(title: string, week: string) {
    Row() {
      Text(title)
        .fontSize(12)
        .fontColor('#8A8F99')
        .layoutWeight(1)
      Button('改日期')
        .fontSize(11)
        .height(26)
        .backgroundColor('#F0F1F3')
        .fontColor('#555B66')
        .onClick(() => {
          this.openWeekEditFor(week);
        })
    }
    .width('100%')
    .padding({ left: 6, top: 8, bottom: 4 })
    .alignItems(VerticalAlign.Center)
  }

  @Builder
  deleteAction(w: Word) {
    Row() {
      Button() {
        SymbolGlyph($r('sys.symbol.ohos_trash'))
          .fontSize(18)
          .fontColor([Color.White])
      }
      .width(50)
      .height(50)
      .backgroundColor('#F53F3F')
      .borderRadius(10)
      .onClick(() => {
        this.removeWord(w);
      })
    }
    .width(62)
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .alignItems(VerticalAlign.Center)
  }

  @Builder
  wordRow(w: Word) {
    Row() {
      Column() {
        Row() {
          Text(w.en)
            .fontSize(18)
            .fontWeight(FontWeight.Medium)
            .fontColor('#14171F')
          if (w.ph.length > 0) {
            Text(w.ph)
              .fontSize(12)
              .fontColor('#8A8F99')
              .margin({ left: 8 })
          }
        }
        .alignItems(VerticalAlign.Center)

        if (w.cn.length > 0) {
          Text(w.cn)
            .fontSize(13)
            .fontColor('#555B66')
            .margin({ top: 4 })
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        } else {
          Text('缺释义，点开可自动查词')
            .fontSize(12)
            .fontColor('#D9822B')
            .margin({ top: 4 })
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      Column() {
        Text(w.pass > 0 ? '✓ ' + w.pass : '新词')
          .fontSize(11)
          .fontColor(w.pass > 0 ? '#2F6BFF' : '#B0B4BC')
        Text(w.date.length >= 10 ? w.date.substring(5) : w.date)
          .fontSize(11)
          .fontColor('#B0B4BC')
          .margin({ top: 4 })
      }
      .alignItems(HorizontalAlign.End)
    }
    .width('100%')
    .padding(14)
    .backgroundColor('#FFFFFF')
    .borderRadius(12)
    .onClick(() => {
      this.openEdit(w);
    })
  }

  @Builder
  weekEditor() {
    Column() {
      Column() {
        Text('调整整周日期')
          .fontSize(20)
          .fontWeight(FontWeight.Bold)
          .fontColor('#14171F')
        Text('当前：' + this.weekChoiceLabel(this.weekEditMon))
          .fontSize(12)
          .fontColor('#8A8F99')
          .margin({ top: 8 })
          .width('100%')

        Text('点选目标周即可，不用填日期。该周单词整体平移，星期不变。')
          .fontSize(11)
          .fontColor('#B0B4BC')
          .margin({ top: 10, bottom: 10 })
          .width('100%')
          .lineHeight(16)

        Scroll() {
          Column({ space: 8 }) {
            ForEach(this.weekChoices, (mon: string) => {
              Row() {
                Column() {
                  Text(this.weekChoiceLabel(mon))
                    .fontSize(14)
                    .fontWeight(mon === this.weekEditMon ? FontWeight.Medium : FontWeight.Normal)
                    .fontColor(mon === this.weekEditMon ? '#2F6BFF' : '#14171F')
                  Text(this.weekWordCount(mon) > 0
                    ? ('已有 ' + this.weekWordCount(mon) + ' 个词')
                    : '无单词')
                    .fontSize(11)
                    .fontColor(this.weekWordCount(mon) > 0 ? '#555B66' : '#B0B4BC')
                    .margin({ top: 2 })
                }
                .alignItems(HorizontalAlign.Start)
                .layoutWeight(1)

                Text(mon === this.weekEditMon ? '当前' : '选这周')
                  .fontSize(11)
                  .fontColor(mon === this.weekEditMon ? '#2F6BFF' : '#8A8F99')
              }
              .width('100%')
              .padding({ left: 12, right: 12, top: 10, bottom: 10 })
              .backgroundColor(mon === this.weekEditMon ? '#F5F8FF' : '#F5F6F8')
              .borderRadius(10)
              .onClick(() => {
                this.pickWeekTarget(mon);
              })
            }, (mon: string) => mon)
          }
          .width('100%')
        }
        .width('100%')
        .constraintSize({ maxHeight: 300 })
        .scrollBar(BarState.Off)

        Row() {
          Blank()
          Button('取消')
            .fontSize(14)
            .fontColor('#555B66')
            .backgroundColor('#F0F1F3')
            .height(42)
            .onClick(() => {
              this.weekConfirmOpen = false;
              this.weekEditOpen = false;
            })
        }
        .width('100%')
        .margin({ top: 16 })
      }
      .width('90%')
      .padding(20)
      .backgroundColor('#FFFFFF')
      .borderRadius(18)
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
  }

  @Builder
  weekConfirm() {
    Column() {
      Column() {
        Text('确认调整')
          .fontSize(19)
          .fontWeight(FontWeight.Bold)
          .fontColor('#14171F')
        Text('这一周的单词会整体平移，星期不变。')
          .fontSize(12)
          .fontColor('#8A8F99')
          .margin({ top: 10 })
          .width('100%')
        Column() {
          Text(weekLabel(this.weekEditMon) + '  →  ' + this.pendNewMon + ' 至 ' + this.pendNewSun)
            .fontSize(13)
            .fontColor('#2F6BFF')
            .width('100%')
          Text('影响单词：' + this.pendMoved + ' 个')
            .fontSize(12)
            .fontColor('#555B66')
            .width('100%')
            .margin({ top: 6 })
          if (this.weekWordCount(this.pendNewMon) > 0) {
            Text('目标周已有 ' + this.weekWordCount(this.pendNewMon) + ' 个词，将合并')
              .fontSize(12)
              .fontColor('#D9822B')
              .width('100%')
              .margin({ top: 6 })
          }
        }
        .width('100%')
        .padding(12)
        .backgroundColor('#F5F8FF')
        .borderRadius(10)
        .margin({ top: 14 })

        Row() {
          Blank()
          Button('取消')
            .fontSize(14)
            .fontColor('#555B66')
            .backgroundColor('#F0F1F3')
            .height(42)
            .margin({ right: 8 })
            .onClick(() => {
              this.cancelWeekConfirm();
            })
          Button('确认')
            .fontSize(14)
            .backgroundColor('#2F6BFF')
            .height(42)
            .onClick(() => {
              this.confirmWeekDate();
            })
        }
        .width('100%')
        .margin({ top: 18 })
      }
      .width('88%')
      .padding(20)
      .backgroundColor('#FFFFFF')
      .borderRadius(18)
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
  }

  @Builder
  spellBanner() {
    if (this.spellState === 'ok') {
      Text('✓ 拼写正确')
        .fontSize(11)
        .fontColor('#1A9C5B')
        .margin({ top: 6 })
        .width('100%')
    } else if (this.spellState === 'lemma') {
      Text('✓ 拼写正确（词形变化，原形：' + this.spellLemma + '）')
        .fontSize(11)
        .fontColor('#1A9C5B')
        .margin({ top: 6 })
        .width('100%')
    } else if (this.spellState === 'aiok') {
      Text('✓ 拼写已复核（AI 词典）')
        .fontSize(11)
        .fontColor('#1A9C5B')
        .margin({ top: 6 })
        .width('100%')
    } else if (this.spellState === 'warn') {
      Column() {
        Text('⚠ 拼写可能有误，点选改为：')
          .fontSize(11)
          .fontColor('#D9822B')
          .width('100%')
        if (this.spellSug.length > 0) {
          Flex({ wrap: FlexWrap.Wrap }) {
            ForEach(this.spellSug, (s: string) => {
              Text(s)
                .fontSize(12)
                .fontColor('#D9822B')
                .backgroundColor('#FFF4E5')
                .padding({ left: 10, right: 10, top: 4, bottom: 4 })
                .borderRadius(12)
                .margin({ right: 6, top: 6 })
                .onClick(() => {
                  this.useSpellSuggestion(s);
                })
            }, (s: string) => s)
          }
          .width('100%')
        }
      }
      .width('100%')
      .margin({ top: 6 })
    } else if (this.spellState === 'unknown') {
      Text('本地词典未收录，拼写未能复核')
        .fontSize(11)
        .fontColor('#D9822B')
        .margin({ top: 6 })
        .width('100%')
    }
  }

  @Builder
  relatedSection() {
    if (this.relBusy && this.related.length === 0) {
      Text('正在整理词性转化词…')
        .fontSize(11)
        .fontColor('#8A8F99')
        .margin({ top: 8 })
        .width('100%')
    }
    if (this.related.length > 0) {
      Row() {
        Text('词性相关词（勾选后先选释义再加入）')
          .fontSize(11)
          .fontColor('#8A8F99')
        Blank()
        if (this.relBusy) {
          Text('AI 补充中…')
            .fontSize(10)
            .fontColor('#8A8F99')
        }
      }
      .width('100%')
      .margin({ top: 10, bottom: 2 })

      ForEach(this.related, (r: RelatedWord, i: number) => {
        Column() {
          Row() {
            Text(this.relSel[i] ? '✓' : '')
              .width(20)
              .height(20)
              .fontSize(13)
              .textAlign(TextAlign.Center)
              .fontColor(Color.White)
              .backgroundColor(this.relSel[i] ? '#2F6BFF' : '#FFFFFF')
              .borderRadius(5)
              .border({ width: 1, color: this.relSel[i] ? '#2F6BFF' : '#C7CBD2' })
              .onClick(() => {
                this.toggleRel(i);
              })
            Text(r.en)
              .fontSize(14)
              .fontWeight(FontWeight.Medium)
              .fontColor('#14171F')
              .margin({ left: 8 })
              .onClick(() => {
                this.toggleRel(i);
              })
            if (r.ph.length > 0) {
              Text(r.ph)
                .fontSize(11)
                .fontColor('#8A8F99')
                .margin({ left: 6 })
            }
            if (r.pos.length > 0) {
              Text(r.pos)
                .fontSize(11)
                .fontColor('#2F6BFF')
                .margin({ left: 6 })
            }
            Blank()
            Text(this.relOpen === i ? '收起释义' : '选释义')
              .fontSize(11)
              .fontColor('#2F6BFF')
              .onClick(() => {
                this.relOpen = this.relOpen === i ? -1 : i;
              })
          }
          .width('100%')
          .padding({ left: 10, right: 10, top: 8, bottom: 8 })
          .alignItems(VerticalAlign.Center)

          if (this.relOpen === i && i < this.relCands.length) {
            Flex({ wrap: FlexWrap.Wrap }) {
              ForEach(this.relCands[i], (c: string, j: number) => {
                Text(c)
                  .fontSize(12)
                  .fontColor(this.isRelMeanSel(i, j) ? Color.White : '#555B66')
                  .backgroundColor(this.isRelMeanSel(i, j) ? '#2F6BFF' : '#EDEFF3')
                  .padding({ left: 10, right: 10, top: 5, bottom: 5 })
                  .borderRadius(12)
                  .margin({ right: 6, top: 6 })
                  .onClick(() => {
                    this.toggleRelMean(i, j);
                  })
              }, (c: string, j: number) => i + '|' + j + '|' + c)
            }
            .width('100%')
            .padding({ left: 10, right: 10, bottom: 8 })
          }
        }
        .width('100%')
        .backgroundColor('#F8F9FB')
        .borderRadius(10)
        .margin({ top: 6 })
      }, (r: RelatedWord, i: number) => i + '|' + r.en)

      Text('勾选词条后展开释义，点选保留要的翻译；按保存会一起加入词库')
        .fontSize(10)
        .fontColor('#B0B4BC')
        .width('100%')
        .margin({ top: 8 })
      Row() {
        Blank()
        Button('加入词库（' + this.selectedRelCount() + '）')
          .fontSize(12)
          .height(32)
          .backgroundColor('#2F6BFF')
          .enabled(this.selectedRelCount() > 0)
          .onClick(() => {
            this.addRelated();
          })
      }
      .width('100%')
      .margin({ top: 6 })
    }
  }

  @Builder
  editor() {
    Column() {
      Column() {
        Scroll() {
          Column() {
            Text(this.editing ? '编辑单词' : '新增单词')
              .fontSize(20)
              .fontWeight(FontWeight.Bold)
              .fontColor('#14171F')

            Text('单词').fontSize(12).fontColor('#8A8F99').margin({ top: 16, bottom: 6 })
            TextInput({ text: $$this.fEn, placeholder: 'apple' })
              .height(42)
              .backgroundColor('#F5F6F8')
              .onChange((v: string) => {
                this.fEn = v;
              })

            this.spellBanner()

            Text('音标（可空）').fontSize(12).fontColor('#8A8F99').margin({ top: 12, bottom: 6 })
            TextInput({ text: $$this.fPh, placeholder: '/ˈæpl/' })
              .height(42)
              .backgroundColor('#F5F6F8')
              .onChange((v: string) => {
                this.fPh = v;
              })

            Text('释义').fontSize(12).fontColor('#8A8F99').margin({ top: 12, bottom: 6 })
            TextInput({ text: $$this.fCn, placeholder: 'n. 苹果；n. 苹果树' })
              .height(42)
              .backgroundColor('#F5F6F8')
              .onChange((v: string) => {
                this.fCn = v;
              })

            if (this.cands.length > 0) {
              Text('候选释义（点选保留）').fontSize(11).fontColor('#8A8F99').margin({ top: 8, bottom: 2 })
              Flex({ wrap: FlexWrap.Wrap }) {
                ForEach(this.cands, (c: string, i: number) => {
                  Text(c)
                    .fontSize(12)
                    .fontColor(this.sel[i] ? Color.White : '#555B66')
                    .backgroundColor(this.sel[i] ? '#2F6BFF' : '#EDEFF3')
                    .padding({ left: 10, right: 10, top: 5, bottom: 5 })
                    .borderRadius(12)
                    .margin({ right: 6, top: 6 })
                    .onClick(() => {
                      const s: boolean[] = this.sel.slice();
                      s[i] = !s[i];
                      this.sel = s;
                      this.syncCn();
                    })
                }, (c: string, i: number) => i.toString() + c)
              }
              .width('100%')
            }

            Button(this.looking ? '查词中…' : '自动查词（拼写复核 + 词性转化词）')
              .width('100%')
              .height(38)
              .fontSize(13)
              .backgroundColor('#EDF2FF')
              .fontColor('#2F6BFF')
              .enabled(!this.looking)
              .margin({ top: 8 })
              .onClick(() => {
                this.autoLookup();
              })

            this.relatedSection()

            Text('录入日期').fontSize(12).fontColor('#8A8F99').margin({ top: 12, bottom: 6 })
            TextInput({ text: $$this.fDate, placeholder: '2026-11-08' })
              .height(42)
              .backgroundColor('#F5F6F8')
              .onChange((v: string) => {
                this.fDate = v;
              })

            Text('所属周：' + weekLabel(mondayOf(this.fDate)) + (mondayOf(this.fDate) === mondayOf(todayStr()) ? '（本周）' : ''))
              .fontSize(11)
              .fontColor('#8A8F99')
              .margin({ top: 6 })
              .width('100%')

            Row() {
              if (this.editing) {
                Button(this.delArmed ? '确认删除' : '删除')
                  .fontSize(14)
                  .fontColor('#D93025')
                  .backgroundColor('#FFECEC')
                  .height(42)
                  .onClick(() => {
                    this.deleteWord();
                  })
              }
              Blank()
              Button('取消')
                .fontSize(14)
                .fontColor('#555B66')
                .backgroundColor('#F0F1F3')
                .height(42)
                .margin({ right: 8 })
                .onClick(() => {
                  this.editorOpen = false;
                })
              Button('保存')
                .fontSize(14)
                .backgroundColor('#2F6BFF')
                .height(42)
                .enabled(!this.looking)
                .onClick(() => {
                  this.saveForm();
                })
            }
            .width('100%')
            .margin({ top: 20 })
          }
          .width('100%')
          .padding(20)
        }
        .width('100%')
        .scrollBar(BarState.Off)
      }
      .width('90%')
      .constraintSize({ maxHeight: '86%' })
      .backgroundColor('#FFFFFF')
      .borderRadius(18)
      .onClick(() => {
      })
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#66000000')
    .justifyContent(FlexAlign.Center)
    .onClick(() => {
      this.editorOpen = false;
    })
  }

  build() {
    Stack({ alignContent: Alignment.BottomEnd }) {
      Column() {
        Row() {
          Column() {
            Text('词库')
              .fontSize(26)
              .fontWeight(FontWeight.Bold)
              .fontColor('#14171F')
            Text(this.weekFilter === ''
              ? (this.words.length + ' 词 · ' + weekCount(this.words) + ' 周')
              : (this.display.length + ' 词 · 筛选：' + this.chipLabel(this.weekFilter)))
              .fontSize(12)
              .fontColor('#8A8F99')
              .margin({ top: 4 })
          }
          .alignItems(HorizontalAlign.Start)
          Blank()
        }
        .width('100%')
        .padding({ left: 20, right: 20, top: 14, bottom: 10 })

        TextInput({ placeholder: '搜索单词或释义', text: $$this.query })
          .height(42)
          .fontSize(14)
          .backgroundColor('#FFFFFF')
          .borderRadius(12)
          .padding({ left: 14 })
          .margin({ left: 16, right: 16, bottom: 8 })
          .onChange((v: string) => {
            this.query = v;
            this.refresh();
          })

        Row() {
          Scroll() {
            Row({ space: 8 }) {
              ForEach(this.weeks, (mon: string) => {
                Text(this.chipLabel(mon))
                  .fontSize(12)
                  .fontColor(this.weekFilter === mon ? Color.White : '#555B66')
                  .backgroundColor(this.weekFilter === mon ? '#2F6BFF' : '#FFFFFF')
                  .padding({ left: 12, right: 12, top: 6, bottom: 6 })
                  .borderRadius(14)
                  .onClick(() => {
                    this.weekFilter = mon;
                    this.refresh();
                  })
              }, (mon: string) => mon === '' ? 'all' : mon)
            }
            .padding({ left: 16, right: 8 })
          }
          .scrollable(ScrollDirection.Horizontal)
          .scrollBar(BarState.Off)
          .layoutWeight(1)
          .height(40)

          Button('＋周')
            .fontSize(12)
            .height(28)
            .margin({ right: 16, left: 4 })
            .backgroundColor('#EDF2FF')
            .fontColor('#2F6BFF')
            .onClick(() => {
              this.addWeek();
            })
        }
        .width('100%')
        .margin({ bottom: 4 })

        if (this.display.length === 0) {
          Column() {
            Text(this.weekFilter === ''
              ? '还没有单词'
              : (this.weekHasWords(this.weekFilter) ? '没有匹配的单词' : '这周还没有单词'))
              .fontSize(16)
              .fontColor('#8A8F99')
            Text('点右下角 + 添加，或到「同步」页从设备下载')
              .fontSize(12)
              .fontColor('#B0B4BC')
              .margin({ top: 8 })
            if (this.weekFilter !== '') {
              Button('在这周新增单词')
                .fontSize(14)
                .height(40)
                .backgroundColor('#2F6BFF')
                .margin({ top: 18 })
                .onClick(() => {
                  this.openNew();
                })
              Button('改日期')
                .fontSize(13)
                .height(36)
                .backgroundColor('#F0F1F3')
                .fontColor('#555B66')
                .margin({ top: 10 })
                .onClick(() => {
                  this.openWeekEditFor(this.weekFilter);
                })
              if (this.customWeeks.indexOf(this.weekFilter) >= 0 && !this.weekHasWords(this.weekFilter)) {
                Button('删除这一周')
                  .fontSize(13)
                  .height(36)
                  .backgroundColor('#FFECEC')
                  .fontColor('#D93025')
                  .margin({ top: 10 })
                  .onClick(() => {
                    this.removeWeek();
                  })
              }
            }
          }
          .layoutWeight(1)
          .width('100%')
          .justifyContent(FlexAlign.Center)
        } else {
          List({ space: 8 }) {
            ForEach(this.rows, (entry: WordRowItem) => {
              if (entry.header) {
                ListItem() {
                  this.weekHeader(entry.title, entry.week)
                }
              } else {
                ListItem() {
                  this.wordRow(entry.word)
                }
                .swipeAction({
                  end: {
                    builder: () => {
                      this.deleteAction(entry.word);
                    },
                    actionAreaDistance: 62
                  }
                })
              }
            }, (entry: WordRowItem) => entry.header
              ? ('h|' + entry.week + '|' + entry.title)
              : ('w|' + entry.word.en + '|' + entry.word.date))
          }
          .layoutWeight(1)
          .width('100%')
          .padding({ left: 16, right: 16 })
          .scrollBar(BarState.Off)
        }
      }
      .width('100%')
      .height('100%')

      Button('+')
        .fontSize(26)
        .fontColor(Color.White)
        .width(56)
        .height(56)
        .borderRadius(28)
        .backgroundColor('#2F6BFF')
        .shadow({ radius: 12, color: '#332F6BFF', offsetY: 4 })
        .margin({ right: 20, bottom: 20 })
        .onClick(() => {
          this.openNew();
        })

      if (this.editorOpen) {
        this.editor()
      }
      if (this.weekEditOpen) {
        this.weekEditor()
      }
      if (this.weekEditOpen && this.weekConfirmOpen) {
        this.weekConfirm()
      }


    }
    .width('100%')
    .height('100%')
  }
}
