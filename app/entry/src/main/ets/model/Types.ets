/**
 * 数据模型与工具函数。
 * 本地词库文件与设备 /words.txt 使用同一格式：
 *   en \t ph \t cn \t date \t pass \t recent
 */

export interface Word {
  en: string;
  ph: string;
  cn: string;
  date: string; // yyyy-MM-dd
  pass: number;
  recent: number;
}

export interface DeviceStatus {
  words: number;
  date: number;
  cam: number;
  ready: number;
  len: number;
  buf: number;
  page: number;
}

export function pad2(n: number): string {
  return n < 10 ? '0' + n : '' + n;
}

export function todayStr(): string {
  const d = new Date();
  return d.getFullYear() + '-' + pad2(d.getMonth() + 1) + '-' + pad2(d.getDate());
}

export function nowTimeStr(): string {
  const d = new Date();
  return pad2(d.getHours()) + ':' + pad2(d.getMinutes()) + ':' + pad2(d.getSeconds());
}

/** 本地日期对应的“天数编号”，与设备端 todayEpoch 一致（1970-01-01 为 0）。 */
export function todayEpochDay(): number {
  const d = new Date();
  return Math.floor(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / 86400000);
}

/** 解析 yyyy-MM-dd，非法返回空数组。 */
export function dateParts(s: string): number[] {
  const out: number[] = [];
  const p: string[] = s.trim().split('-');
  if (p.length !== 3) {
    return out;
  }
  const y = Number(p[0]);
  const m = Number(p[1]);
  const d = Number(p[2]);
  if (isNaN(y) || isNaN(m) || isNaN(d)) {
    return out;
  }
  if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) {
    return out;
  }
  out.push(y);
  out.push(m);
  out.push(d);
  return out;
}

export function epochDayOfDate(s: string): number {
  const p = dateParts(s);
  if (p.length !== 3) {
    return todayEpochDay();
  }
  return Math.floor(Date.UTC(p[0], p[1] - 1, p[2]) / 86400000);
}

export function dateStrOf(day: number): string {
  const dt = new Date(day * 86400000);
  return dt.getUTCFullYear() + '-' + pad2(dt.getUTCMonth() + 1) + '-' + pad2(dt.getUTCDate());
}

/** 该日期所在周的周一（yyyy-MM-dd）。 */
export function mondayOf(dateStr: string): string {
  const day = epochDayOfDate(dateStr);
  const dow = new Date(day * 86400000).getUTCDay(); // 0=周日
  const off = (dow + 6) % 7;
  return dateStrOf(day - off);
}

export function weekLabel(monday: string): string {
  const p = dateParts(monday);
  if (p.length !== 3) {
    return monday;
  }
  const q = dateParts(dateStrOf(epochDayOfDate(monday) + 6));
  if (q.length !== 3) {
    return monday;
  }
  return p[1] + '.' + p[2] + ' – ' + q[1] + '.' + q[2];
}

/** 周序号：按周一升序，最老的一周为 W1，与 CYD 固件的编号一致 */
export function weekNoLabel(monday: string, weeks: string[]): string {
  const sorted: string[] = weeks.filter((w: string) => w.length > 0).sort();
  const i = sorted.indexOf(monday);
  return i >= 0 ? ('W' + (i + 1)) : '';
}

export function sortWords(list: Word[]): Word[] {
  const arr: Word[] = list.slice();
  arr.sort((a: Word, b: Word) => {
    if (a.date === b.date) {
      if (a.en === b.en) {
        return 0;
      }
      return a.en < b.en ? -1 : 1;
    }
    return a.date < b.date ? 1 : -1;
  });
  return arr;
}

export function parseTxt(text: string): Word[] {
  const out: Word[] = [];
  const lines: string[] = text.split('\n');
  for (let i = 0; i < lines.length; i++) {
    const line = lines[i].trim();
    if (line.length === 0) {
      continue;
    }
    const f: string[] = line.split('\t');
    if (f.length < 4 || f[0].length === 0) {
      continue;
    }
    const w: Word = {
      en: f[0],
      ph: f.length > 1 ? f[1] : '',
      cn: f.length > 2 ? f[2] : '',
      date: f.length > 3 && dateParts(f[3]).length === 3 ? f[3] : todayStr(),
      pass: f.length > 4 ? Number(f[4]) : 0,
      recent: f.length > 5 ? Number(f[5]) : 0
    };
    if (isNaN(w.pass)) {
      w.pass = 0;
    }
    if (isNaN(w.recent)) {
      w.recent = 0;
    }
    out.push(w);
  }
  return out;
}

export function toTxt(list: Word[]): string {
  const rows: string[] = [];
  for (let i = 0; i < list.length; i++) {
    const w = list[i];
    rows.push([w.en, w.ph, w.cn, w.date, '' + w.pass, '' + w.recent].join('\t'));
  }
  return rows.join('\n');
}

/** 本地库里一共有多少周。 */
export function weekCount(list: Word[]): number {
  const set = new Set<string>();
  for (let i = 0; i < list.length; i++) {
    set.add(mondayOf(list[i].date));
  }
  return set.size;
}
