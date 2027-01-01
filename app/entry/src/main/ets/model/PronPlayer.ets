// AVPlayer 实例复用策略：短音频逐次新建
import { media } from '@kit.MediaKit';
import { fileIo as fs } from '@kit.CoreFileKit';

/**
 * 手机上播放单词发音。
 *
 * 每次播放新建一个 AVPlayer，播完自动 release —— 单词音频很短（<2s），
 * 这样不用维护状态机，也不会出现"上一句还在响"的重叠问题。
 */
export class PronPlayer {
  private current: media.AVPlayer | null = null;
  private currentFd: number = -1;

  /** 释放上一个播放器（含文件句柄） */
  private dispose(): void {
    const p = this.current;
    const fd = this.currentFd;
    this.current = null;
    this.currentFd = -1;
    if (p !== null) {
      try {
        p.release();
      } catch (e) {
        // 已释放
      }
    }
    if (fd >= 0) {
      try {
        fs.closeSync(fd);
      } catch (e) {
        // 已关闭
      }
    }
  }

  private async safePrepare(av: media.AVPlayer): Promise<void> {
    try {
      await av.prepare();
    } catch (e) {
      this.dispose();
    }
  }

  private async safePlay(av: media.AVPlayer): Promise<void> {
    try {
      await av.play();
    } catch (e) {
      this.dispose();
    }
  }

  /** 播放本地音频文件（mp3 / wav 均可） */
  async playFile(path: string): Promise<void> {
    this.dispose();
    const st = fs.statSync(path);
    if (st.size <= 0) {
      throw new Error('音频为空');
    }
    const file = fs.openSync(path, fs.OpenMode.READ_ONLY);
    const av = await media.createAVPlayer();
    this.current = av;
    this.currentFd = file.fd;

    av.on('stateChange', (state: string) => {
      if (state === 'initialized') {
        this.safePrepare(av);
      } else if (state === 'prepared') {
        this.safePlay(av);
      } else if (state === 'completed') {
        if (this.current === av) {
          this.dispose();
        }
      }
    });
    av.on('error', () => {
      if (this.current === av) {
        this.dispose();
      }
    });

    av.fdSrc = { fd: file.fd, offset: 0, length: st.size };
  }

  stop(): void {
    this.dispose();
  }
}
