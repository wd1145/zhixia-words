import { fileIo as fs } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';

/**
 * pass 合并基线：记录“上次同步时双方一致的 pass 值”。
 *
 * 合并规则（与固件语义对齐：Know 时 pass+1，Forgot 时 pass 归零）：
 *   - 首次同步（没有基线）：取双方较大值，避免重复计数
 *   - 任一方 pass = 0 且基线 > 0：视为“忘记”，合并结果归零
 *   - 否则：基线 + 手机新增 + 设备新增（新增 = 当前值 - 基线，只取正数）
 */
export class PassBase {
  private static path(ctx: common.UIAbilityContext): string {
    return ctx.filesDir + '/passbase.txt';
  }

  static load(ctx: common.UIAbilityContext): Map<string, number> {
    const map = new Map<string, number>();
    try {
      const p = PassBase.path(ctx);
      if (!fs.accessSync(p)) {
        return map;
      }
      const lines: string[] = fs.readTextSync(p).split('\n');
      for (let i = 0; i < lines.length; i++) {
        const line = lines[i].trim();
        if (line.length === 0) {
          continue;
        }
        const tab = line.indexOf('\t');
        if (tab <= 0) {
          continue;
        }
        const en = line.substring(0, tab);
        const v = Number(line.substring(tab + 1));
        if (!isNaN(v)) {
          map.set(en.toLowerCase(), v);
        }
      }
    } catch (e) {
      // 读失败当空基线
    }
    return map;
  }

  static save(ctx: common.UIAbilityContext, map: Map<string, number>): void {
    try {
      const parts: string[] = [];
      map.forEach((v: number, k: string) => {
        parts.push(k + '\t' + v);
      });
      const f = fs.openSync(PassBase.path(ctx), fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
      fs.writeSync(f.fd, parts.join('\n'));
      fs.closeSync(f);
    } catch (e) {
      // 写失败忽略
    }
  }
}

export function mergePass(local: number, device: number, base: number, known: boolean): number {
  if (!known) {
    return Math.max(local, device);
  }
  if (base > 0 && (local === 0 || device === 0)) {
    return 0;
  }
  let merged = base;
  if (local > base) {
    merged += local - base;
  }
  if (device > base) {
    merged += device - base;
  }
  if (merged < local) {
    merged = local;
  }
  if (merged < device) {
    merged = device;
  }
  if (merged > 250) {
    merged = 250;
  }
  return merged;
}
