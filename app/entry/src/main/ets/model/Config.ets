import { fileIo as fs } from '@kit.CoreFileKit';
import { common } from '@kit.AbilityKit';

export interface ConfigData {
  ip: string;
  key: string;
  pron: string;
}

/**
 * 极简配置：设备 IP + DeepSeek API Key + 自动发音开关。
 * 文件格式 key=value（兼容旧版只有一行 IP 的文件）。
 */
export class Config {
  private static path(ctx: common.UIAbilityContext): string {
    return ctx.filesDir + '/config.txt';
  }

  static load(ctx: common.UIAbilityContext): ConfigData {
    const data: ConfigData = { ip: '', key: '', pron: '' };
    try {
      const p = Config.path(ctx);
      if (!fs.accessSync(p)) {
        return data;
      }
      const lines: string[] = fs.readTextSync(p).split('\n');
      for (let i = 0; i < lines.length; i++) {
        const line = lines[i].trim();
        if (line.length === 0) {
          continue;
        }
        const eq = line.indexOf('=');
        if (eq < 0) {
          if (data.ip.length === 0) {
            data.ip = line;
          }
          continue;
        }
        const k = line.substring(0, eq).trim();
        const v = line.substring(eq + 1).trim();
        if (k === 'ip') {
          data.ip = v;
        } else if (k === 'key') {
          data.key = v;
        } else if (k === 'pron') {
          data.pron = v;
        }
      }
    } catch (e) {
      // 读失败按空配置处理
    }
    return data;
  }

  static save(ctx: common.UIAbilityContext, data: ConfigData): void {
    try {
      const p = Config.path(ctx);
      const file = fs.openSync(p, fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC);
      fs.writeSync(file.fd, 'ip=' + data.ip + '\nkey=' + data.key + '\npron=' + data.pron + '\n');
      fs.closeSync(file);
    } catch (e) {
      // 写失败不影响主流程
    }
  }

  static loadIp(ctx: common.UIAbilityContext, def: string): string {
    const d = Config.load(ctx);
    return d.ip.length > 0 ? d.ip : def;
  }

  static loadKey(ctx: common.UIAbilityContext): string {
    return Config.load(ctx).key;
  }

  static saveIp(ctx: common.UIAbilityContext, ip: string): void {
    const d = Config.load(ctx);
    d.ip = ip.trim();
    Config.save(ctx, d);
  }

  static saveKey(ctx: common.UIAbilityContext, key: string): void {
    const d = Config.load(ctx);
    d.key = key.trim();
    Config.save(ctx, d);
  }

  static loadAutoPron(ctx: common.UIAbilityContext): boolean {
    return Config.load(ctx).pron === '1';
  }

  static saveAutoPron(ctx: common.UIAbilityContext, on: boolean): void {
    const d = Config.load(ctx);
    d.pron = on ? '1' : '0';
    Config.save(ctx, d);
  }
}
