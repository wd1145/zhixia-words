import { fileIo as fs } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';
import { Word, parseTxt, sortWords, toTxt } from './Types';

/**
 * 词库本地存储：文件格式与设备端 words.txt 完全一致，
 * 所以“上传”就是把文件内容 POST 到 /upload。
 */
export class WordStore {
  private path: string = '';
  private weeksPath: string = '';

  init(ctx: common.UIAbilityContext): void {
    this.path = ctx.filesDir + '/words.txt';
    this.weeksPath = ctx.filesDir + '/weeks.txt';
  }

  getPath(): string {
    return this.path;
  }

  load(): Word[] {
    if (this.path.length === 0) {
      return [];
    }
    try {
      if (!fs.accessSync(this.path)) {
        return [];
      }
      const text: string = fs.readTextSync(this.path);
      return sortWords(parseTxt(text));
    } catch (e) {
      return [];
    }
  }

  save(list: Word[]): boolean {
    if (this.path.length === 0) {
      return false;
    }
    try {
      const file = fs.openSync(this.path, fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
      fs.writeSync(file.fd, toTxt(list));
      fs.closeSync(file);
      return true;
    } catch (e) {
      return false;
    }
  }

  /** 手动新增的空周（周一日期 yyyy-MM-dd），一行一个。 */
  loadWeeks(): string[] {
    const out: string[] = [];
    if (this.weeksPath.length === 0) {
      return out;
    }
    try {
      if (!fs.accessSync(this.weeksPath)) {
        return out;
      }
      const lines: string[] = fs.readTextSync(this.weeksPath).split('\n');
      for (let i = 0; i < lines.length; i++) {
        const s = lines[i].trim();
        if (s.length >= 10 && out.indexOf(s) < 0) {
          out.push(s);
        }
      }
    } catch (e) {
      // 读失败当没有
    }
    return out;
  }

  saveWeeks(weeks: string[]): void {
    if (this.weeksPath.length === 0) {
      return;
    }
    try {
      const file = fs.openSync(this.weeksPath, fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
      fs.writeSync(file.fd, weeks.join('\n'));
      fs.closeSync(file);
    } catch (e) {
      // 写失败忽略
    }
  }
}
