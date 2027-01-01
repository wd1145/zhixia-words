import { Word, epochDayOfDate, mondayOf, todayEpochDay, todayStr } from './Types';

/** 距今天数（不小于 0），对应固件 wDaysSince()。 */
export function daysSince(w: Word): number {
  const d = todayEpochDay() - epochDayOfDate(w.date);
  return d < 0 ? 0 : d;
}

/** 词龄（周）：今天所在周与词所在周相差几周，对应 wWordAgeWeeks()。 */
export function weekAge(w: Word): number {
  const nowMon = mondayOf(todayStr());
  const wMon = mondayOf(w.date);
  const d = epochDayOfDate(nowMon) - epochDayOfDate(wMon);
  const weeks = Math.floor(d / 7);
  return weeks < 0 ? 0 : weeks;
}

export function buildRecite(words: Word[]): Word[] {
  const out: Word[] = [];
  for (let i = 0; i < words.length; i++) {
    if (daysSince(words[i]) <= 21) {
      out.push(words[i]);
    }
  }
  return out;
}

export function buildQuiz(words: Word[]): Word[] {
  const out: Word[] = [];
  for (let i = 0; i < words.length; i++) {
    const w = words[i];
    if (daysSince(w) <= 21 && w.pass <= 3) {
      out.push(w);
    }
  }
  return out;
}

export function weekWords(words: Word[], monday: string): Word[] {
  const out: Word[] = [];
  for (let i = 0; i < words.length; i++) {
    if (mondayOf(words[i].date) === monday) {
      out.push(words[i]);
    }
  }
  return out;
}

/** 背诵模式权重：((6-pass)^2+1) + 超 28 天 +3，对应 wWeightFor()。 */
export function weightRecite(w: Word): number {
  let p = w.pass;
  if (p > 5) {
    p = 5;
  }
  let x = (6 - p) * (6 - p) + 1;
  if (daysSince(w) > 28) {
    x += 3;
  }
  return x;
}

/** 检测模式权重：及格线内按 pass 衰减，7/14 天再打折，对应 wDrawWeight100()。 */
export function weightQuiz(w: Word): number {
  let p = w.pass;
  if (p > 3) {
    p = 3;
  }
  let base = (4 - p) * 25;
  const ds = daysSince(w);
  if (ds > 14) {
    base = Math.floor(base * 0.85);
  } else if (ds > 7) {
    base = Math.floor(base * 0.9);
  }
  return base;
}

interface Keyed {
  en: string;
  key: number;
}

/** 加权洗牌：key = random*100/weight，升序，越该复习的越靠前。 */
export function weightedShuffle(list: Word[]): string[] {
  const arr: Keyed[] = [];
  for (let i = 0; i < list.length; i++) {
    const k = Math.random() * 65536 * 100 / weightRecite(list[i]);
    arr.push({ en: list[i].en, key: k });
  }
  arr.sort((a: Keyed, b: Keyed) => a.key - b.key);
  const out: string[] = [];
  for (let i = 0; i < arr.length; i++) {
    out.push(arr[i].en);
  }
  return out;
}

/** 背诵队列：本周（词龄 0）的词重复一次，对应 wAddWeekRepeat()。 */
export function buildReciteQueue(list: Word[]): string[] {
  const order = weightedShuffle(list);
  const extra: string[] = [];
  for (let i = 0; i < list.length; i++) {
    if (weekAge(list[i]) === 0) {
      extra.push(list[i].en);
    }
  }
  return order.concat(extra);
}

/** 检测模式：不放回加权抽取，返回 null 表示抽完。 */
export function pickQuiz(list: Word[], seen: string[]): string {
  let sum = 0;
  for (let i = 0; i < list.length; i++) {
    if (seen.indexOf(list[i].en) < 0) {
      sum += weightQuiz(list[i]);
    }
  }
  if (sum <= 0) {
    return '';
  }
  let r = Math.random() * sum;
  for (let i = 0; i < list.length; i++) {
    const w = list[i];
    if (seen.indexOf(w.en) >= 0) {
      continue;
    }
    r -= weightQuiz(w);
    if (r < 0) {
      return w.en;
    }
  }
  return '';
}
