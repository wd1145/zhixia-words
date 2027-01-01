import { http } from '@kit.NetworkKit';

/** 与 CYD 固件里的 WebServer 通信。 */
export class DeviceApi {
  /** "192.168.4.1" -> "http://192.168.4.1" */
  static normalize(input: string): string {
    let base = input.trim();
    if (base.length === 0) {
      return '';
    }
    if (!base.startsWith('http://') && !base.startsWith('https://')) {
      base = 'http://' + base;
    }
    while (base.length > 0 && base.endsWith('/')) {
      base = base.substring(0, base.length - 1);
    }
    return base;
  }

  static async get(url: string): Promise<string> {
    const req = http.createHttp();
    try {
      const resp = await req.request(url, {
        method: http.RequestMethod.GET,
        connectTimeout: 8000,
        readTimeout: 20000,
        expectDataType: http.HttpDataType.STRING
      });
      if (resp.responseCode !== http.ResponseCode.OK) {
        throw new Error('HTTP ' + resp.responseCode);
      }
      return resp.result as string;
    } finally {
      req.destroy();
    }
  }

  static async postText(url: string, body: string): Promise<string> {
    const req = http.createHttp();
    try {
      const resp = await req.request(url, {
        method: http.RequestMethod.POST,
        header: { 'Content-Type': 'text/plain; charset=utf-8' },
        extraData: body,
        connectTimeout: 8000,
        readTimeout: 30000,
        expectDataType: http.HttpDataType.STRING
      });
      if (resp.responseCode !== http.ResponseCode.OK) {
        throw new Error('HTTP ' + resp.responseCode);
      }
      return resp.result as string;
    } finally {
      req.destroy();
    }
  }
}
