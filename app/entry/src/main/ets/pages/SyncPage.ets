import { common } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { promptAction } from '@kit.ArkUI';
import { Config } from '../model/Config';
import { PassBase, mergePass } from '../model/PassMerge';
import { WordStore } from '../model/WordStore';
import { LocalDict } from '../model/LocalDict';
import { DictApi } from '../net/DictApi';
import { DeviceApi } from '../net/DeviceApi';
import { PronPack, PronProgress, PronStats } from '../model/PronPack';
import {
  DeviceStatus,
  Word,
  dateStrOf,
  parseTxt,
  sortWords,
  todayEpochDay,
  todayStr,
  toTxt,
  weekCount
} from '../model/Types';

interface MergeStats {
  remote: number;
  added: number;
  updated: number;
}

@Component
export struct SyncPage {
  @State ip: string = '192.168.4.1';
  @State log: string = '';
  @State busy: boolean = false;
  @State localCount: number = 0;
  @State localWeeks: number = 0;
  @State deviceWords: number = -1;
  @State deviceDate: string = '--';
  @State apiKey: string = '';
  @State missing: number = 0;
  @State pronDone: number = 0;
  @State pronTotal: number = 0;
  @State pronMsg: string = '未生成';
  @State pronLocal: number = 0;
  @State pronStage: string = '';

  private store: WordStore = new WordStore();
  private dict: LocalDict = new LocalDict();
  private pack: PronPack = new PronPack();

  /** 拉取设备词库并按「新增 pass 累加」规则合并到本地。 */
  private async pullMerge(base: string): Promise<MergeStats> {
    const ctx = getContext(this) as common.UIAbilityContext;
    const txt = await DeviceApi.get(base + '/words.txt');
    const remote = parseTxt(txt);
    const local = this.store.load();
    const passBase = PassBase.load(ctx);

    const index = new Map<string, number>();
    for (let i = 0; i < local.length; i++) {
      index.set(local[i].en.toLowerCase(), i);
    }

    let added = 0;
    let updated = 0;
    for (let j = 0; j < remote.length; j++) {
      const r = remote[j];
      const key = r.en.toLowerCase();
      const hit = index.get(key);
      if (hit === undefined) {
        const nw: Word = {
          en: r.en,
          ph: r.ph,
          cn: r.cn,
          date: r.date,
          pass: r.pass,
          recent: r.recent
        };
        local.push(nw);
        index.set(key, local.length - 1);
        passBase.set(key, r.pass);
        added++;
      } else {
        const known = passBase.has(key);
        const basePass = known ? (passBase.get(key) as number) : 0;
        const merged = mergePass(local[hit].pass, r.pass, basePass, known);
        local[hit].pass = merged;
        local[hit].recent = (local[hit].recent !== 0 || r.recent !== 0) ? 1 : 0;
        if (local[hit].ph.length === 0) {
          local[hit].ph = r.ph;
        }
        if (local[hit].cn.length === 0) {
          local[hit].cn = r.cn;
        }
        passBase.set(key, merged);
        updated++;
      }
    }

    const mergedWords = sortWords(local);
    this.store.save(mergedWords);
    PassBase.save(ctx, passBase);
    this.localCount = mergedWords.length;
    this.localWeeks = weekCount(mergedWords);
    this.refreshMissing();
    this.bumpWordsVersion();

    const stats: MergeStats = { remote: remote.length, added: added, updated: updated };
    return stats;
  }

  aboutToAppear(): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    this.store.init(ctx);
    this.dict.warmUp(ctx);
    this.pack.init(ctx);
    this.ip = Config.loadIp(ctx, this.ip);
    this.apiKey = Config.loadKey(ctx);
    const list = this.store.load();
    this.localCount = list.length;
    this.localWeeks = weekCount(list);
    this.missing = this.countMissing(list);
    this.push('手机先连设备热点 WordDevice（密码 12345678），或与设备同一路由器后填设备 IP');
  }

  private push(msg: string): void {
    const d = new Date();
    const t = (d.getHours() < 10 ? '0' : '') + d.getHours() + ':' +
      (d.getMinutes() < 10 ? '0' : '') + d.getMinutes() + ':' +
      (d.getSeconds() < 10 ? '0' : '') + d.getSeconds();
    let next = '[' + t + '] ' + msg + '\n' + this.log;
    if (next.length > 6000) {
      next = next.substring(0, 6000);
    }
    this.log = next;
  }

  private base(): string {
    return DeviceApi.normalize(this.ip);
  }

  private saveIp(): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    Config.saveIp(ctx, this.ip);
  }

  /** 通知词库页重新读盘：下载/合并后列表立即刷新。 */
  private bumpWordsVersion(): void {
    const cur = AppStorage.get<number>('wordsVersion');
    AppStorage.setOrCreate<number>('wordsVersion', (cur === undefined ? 0 : cur) + 1);
  }

  private countMissing(list: Word[]): number {
    let n = 0;
    for (let i = 0; i < list.length; i++) {
      if (list[i].cn.trim().length === 0 || list[i].ph.trim().length === 0) {
        n++;
      }
    }
    return n;
  }

  private refreshMissing(): void {
    this.missing = this.countMissing(this.store.load());
  }

  private saveKey(): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    Config.saveKey(ctx, this.apiKey);
    this.push(this.apiKey.trim().length > 0 ? 'DeepSeek API Key 已保存（本机）' : '已清空 DeepSeek API Key');
    promptAction.showToast({ message: '已保存' });
  }

  /** 补全缺失音标/释义：先本地 ECDICT，剩余再用 AI（一次最多 10 个）。 */
  private async fillMissing(): Promise<void> {
    if (this.busy) {
      return;
    }
    const list = this.store.load();
    const ctx = getContext(this) as common.UIAbilityContext;

    // 1) 本地离线词典：全部扫一遍，命中即补
    let localOk = 0;
    for (let i = 0; i < list.length; i++) {
      const w = list[i];
      const needPh = w.ph.trim().length === 0;
      const needCn = w.cn.trim().length === 0;
      if (!needPh && !needCn) {
        continue;
      }
      const hit = this.dict.lookup(ctx, w.en);
      if (hit === null) {
        continue;
      }
      if (needPh && hit.ph.length > 0) {
        w.ph = hit.ph;
      }
      if (needCn && hit.meanings.length > 0) {
        w.cn = hit.meanings.join('；');
      }
      localOk++;
    }
    if (localOk > 0) {
      this.store.save(list);
      this.push('本地词典补全 ' + localOk + ' 个词');
    }

    // 2) 剩下的交给 AI
    const key = this.apiKey.trim();
    let aiOk = 0;
    let fail = 0;
    if (key.length > 0) {
      this.busy = true;
      try {
        let tried = 0;
        for (let i = 0; i < list.length; i++) {
          if (tried >= 10) {
            break;
          }
          const w = list[i];
          const needPh = w.ph.trim().length === 0;
          const needCn = w.cn.trim().length === 0;
          if (!needPh && !needCn) {
            continue;
          }
          tried++;
          this.push('AI 查词 ' + tried + '：' + w.en + ' …');
          try {
            const e = await DictApi.lookup(key, w.en);
            if (needPh && e.ph.length > 0) {
              w.ph = e.ph;
            }
            if (needCn && e.meanings.length > 0) {
              w.cn = e.meanings.join('；');
            }
            aiOk++;
          } catch (err) {
            fail++;
            this.push('AI 失败：' + w.en + '（' + (err as Error).message + '）');
          }
        }
      } finally {
        this.busy = false;
      }
    } else if (localOk === 0) {
      this.push('本地词典未收录，且未配置 DeepSeek Key');
    }

    this.store.save(list);
    this.localCount = list.length;
    this.localWeeks = weekCount(list);
    this.refreshMissing();
    this.bumpWordsVersion();
    this.push('补全完成：本地 ' + localOk + '，AI ' + aiOk + '，失败 ' + fail);
    promptAction.showToast({ message: '本地 ' + localOk + ' 个，AI ' + aiOk + ' 个' });
  }

  private applyStatus(raw: string): void {
    try {
      const st = JSON.parse(raw) as DeviceStatus;
      this.deviceWords = st.words;
      this.deviceDate = dateStrOf(st.date);
    } catch (e) {
      this.deviceWords = -1;
    }
  }

  private async testConn(): Promise<void> {
    if (this.busy) {
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    this.busy = true;
    try {
      this.push('连接 ' + base + ' …');
      const pong = await DeviceApi.get(base + '/ping');
      this.push('设备在线：' + pong.trim());
      const st = await DeviceApi.get(base + '/status');
      this.applyStatus(st);
      this.push('设备词库 ' + this.deviceWords + ' 词，设备日期 ' + this.deviceDate);
      this.saveIp();
    } catch (e) {
      const err = e as BusinessError;
      this.deviceWords = -1;
      this.push('连接失败：' + (err.message !== undefined ? err.message : '网络错误'));
    } finally {
      this.busy = false;
    }
  }

  private async syncTime(): Promise<void> {
    if (this.busy) {
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    this.busy = true;
    try {
      await DeviceApi.get(base + '/setdate?d=' + todayEpochDay());
      await DeviceApi.get(base + '/time?epoch=' + Math.floor(Date.now() / 1000));
      this.push('设备日期已校准为 ' + todayStr());
    } catch (e) {
      const err = e as BusinessError;
      this.push('校准失败：' + (err.message !== undefined ? err.message : '网络错误'));
    } finally {
      this.busy = false;
    }
  }

  private askUpload(): void {
    if (this.localCount === 0) {
      this.push('本地没有单词，先添加或从设备下载');
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    AlertDialog.show({
      title: '合并后上传',
      message: '会先读取设备当前的 pass，把手机新增的 pass 累加到设备（任一方忘记则归零），再把 ' + this.localCount + ' 个词整体写回设备。',
      autoCancel: true,
      alignment: DialogAlignment.Center,
      primaryButton: {
        value: '取消',
        action: () => {
        }
      },
      secondaryButton: {
        value: '合并上传',
        fontColor: '#2F6BFF',
        action: () => {
          this.doUpload();
        }
      }
    });
  }

  /** 一键：先全部生成到手机，再自动上传到设备 */
  /** 生成：只下载手机本地还没有的 */
  private async doPronGen(): Promise<void> {
    if (this.busy) {
      return;
    }
    const list = this.store.load();
    if (list.length === 0) {
      this.push('本地还没有单词');
      return;
    }
    this.busy = true;
    this.pronStage = '生成';
    this.pronDone = 0;
    this.pronTotal = 0;
    this.pronMsg = '检查已有文件…';
    this.push('开始生成发音（只处理缺失的）');
    try {
      const g: PronStats = await this.pack.generate(list, (p: PronProgress) => {
        this.pronDone = p.index;
        this.pronTotal = p.total;
        this.pronMsg = p.word + '：' + p.msg;
        this.log = '[生成 ' + p.index + '/' + p.total + '] ' + p.word + ' ' + p.msg + '\n' + this.log;
        if (this.log.length > 6000) {
          this.log = this.log.substring(0, 6000);
        }
      });
      this.pronLocal = this.pack.countLocal(list);
      this.pronStage = '';
      if (g.total === 0) {
        this.pronMsg = '全部已生成，无需操作（共 ' + this.pronLocal + ' 个）';
      } else {
        this.pronMsg = '生成完成：新增 ' + g.uploaded + '，无音频 ' + g.noAudio +
          '，跳过已有 ' + g.skipped;
      }
      this.push('发音生成 → ' + this.pronMsg);
    } catch (e) {
      const err = e as BusinessError;
      this.pronStage = '';
      this.pronMsg = '生成中断';
      this.push('生成失败：' + (err.message !== undefined ? err.message : '网络错误'));
    } finally {
      this.busy = false;
    }
  }

  /** 上传：只传设备上还没有的 */
  private async doPronUp(): Promise<void> {
    if (this.busy) {
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    const list = this.store.load();
    if (list.length === 0) {
      this.push('本地还没有单词');
      return;
    }
    this.busy = true;
    this.pronStage = '上传';
    this.pronDone = 0;
    this.pronTotal = 0;
    this.pronMsg = '检查设备已有文件…';
    this.push('开始上传发音（只处理设备缺失的）');
    try {
      const u: PronStats = await this.pack.uploadAll(base, list, (p: PronProgress) => {
        this.pronDone = p.index;
        this.pronTotal = p.total;
        this.pronMsg = p.word + '：' + p.msg;
        this.log = '[上传 ' + p.index + '/' + p.total + '] ' + p.word + ' ' + p.msg + '\n' + this.log;
        if (this.log.length > 6000) {
          this.log = this.log.substring(0, 6000);
        }
      });
      this.pronStage = '';
      if (u.total === 0 && u.failed === 0) {
        this.pronMsg = '设备已是最新，无需操作（已有 ' + u.skipped + ' 个）';
      } else {
        this.pronMsg = '上传完成：新增 ' + u.uploaded + '，设备已有 ' + u.skipped +
          '，无音频 ' + u.noAudio + '，失败 ' + u.failed;
      }
      this.push('发音上传 → ' + this.pronMsg);
    } catch (e) {
      const err = e as BusinessError;
      this.pronStage = '';
      this.pronMsg = '上传中断';
      this.push('上传失败：' + (err.message === undefined ? '网络错误' : err.message));
    } finally {
      this.busy = false;
    }
  }

  private async doPronTest(): Promise<void> {
    if (this.busy) {
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    const list = this.store.load();
    if (list.length === 0) {
      this.push('本地还没有单词');
      return;
    }
    this.busy = true;
    const word: string = list[0].en;
    this.pronMsg = '测试 ' + word + ' …';
    try {
      const r: string = await this.pack.testOne(base, list[0]);
      this.pronMsg = '测试成功：' + r;
      this.push('发音测试 ' + word + ' → ' + r);
    } catch (e) {
      const err = e as BusinessError;
      this.pronMsg = '测试失败';
      this.push('发音测试失败：' + (err.message !== undefined ? err.message : '网络错误'));
    } finally {
      this.busy = false;
    }
  }

  private async doUpload(): Promise<void> {
    if (this.busy) {
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    this.busy = true;
    try {
      // 先拉取设备当前 pass 并累加，再上传合并后的结果
      const st = await this.pullMerge(base);
      const list = this.store.load();
      await DeviceApi.get(base + '/setdate?d=' + todayEpochDay());
      const resp = await DeviceApi.postText(base + '/upload', toTxt(list));

      // 上传成功后，本地词也建立基线，避免下次重复累加
      const ctx = getContext(this) as common.UIAbilityContext;
      const pb = PassBase.load(ctx);
      for (let i = 0; i < list.length; i++) {
        pb.set(list[i].en.toLowerCase(), list[i].pass);
      }
      PassBase.save(ctx, pb);

      this.push('合并并上传成功：' + list.length + ' 词（设备新增 ' + st.added + '，合并 pass ' + st.updated + '）');
      const raw = await DeviceApi.get(base + '/status');
      this.applyStatus(raw);
      this.saveIp();
    } catch (e) {
      const err = e as BusinessError;
      this.push('上传失败：' + (err.message !== undefined ? err.message : '网络错误'));
    } finally {
      this.busy = false;
    }
  }

  private async doDownload(): Promise<void> {
    if (this.busy) {
      return;
    }
    const base = this.base();
    if (base.length === 0) {
      this.push('请先填写设备 IP');
      return;
    }
    this.busy = true;
    try {
      const st = await this.pullMerge(base);
      this.push('合并完成：设备 ' + st.remote + ' 词，新增 ' + st.added + '，合并 pass ' + st.updated);
      if (st.added > 0) {
        promptAction.showToast({ message: '已计入词库：+' + st.added + ' 词' });
      }
      if (this.missing > 0) {
        this.push('有 ' + this.missing + ' 个词缺音标/释义，可点「补全缺失」');
      }
      const raw = await DeviceApi.get(base + '/status');
      this.applyStatus(raw);
      this.saveIp();
    } catch (e) {
      const err = e as BusinessError;
      this.push('下载失败：' + (err.message !== undefined ? err.message : '网络错误'));
    } finally {
      this.busy = false;
    }
  }

  @Builder
  cardTitle(title: string, sub: string) {
    Column() {
      Text(title)
        .fontSize(16)
        .fontWeight(FontWeight.Medium)
        .fontColor('#14171F')
      Text(sub)
        .fontSize(12)
        .fontColor('#8A8F99')
        .margin({ top: 3 })
    }
    .alignItems(HorizontalAlign.Start)
    .width('100%')
  }

  build() {
    Scroll() {
      Column({ space: 12 }) {
        Row() {
          Column() {
            Text('同步')
              .fontSize(26)
              .fontWeight(FontWeight.Bold)
              .fontColor('#14171F')
            Text('把词库推到 CYD，或把设备背诵进度拉回来')
              .fontSize(12)
              .fontColor('#8A8F99')
              .margin({ top: 4 })
          }
          .alignItems(HorizontalAlign.Start)
          Blank()
          if (this.busy) {
            LoadingProgress()
              .width(22)
              .height(22)
              .color('#2F6BFF')
          }
        }
        .width('100%')
        .padding({ top: 14, bottom: 4 })

        Column() {
          Column() {
            Row() {
              Text('设备连接')
                .fontSize(16)
                .fontWeight(FontWeight.Medium)
                .fontColor('#14171F')
              Text(this.deviceWords < 0 ? '未连接' : '已连接')
                .fontSize(11)
                .fontColor(this.deviceWords < 0 ? '#8A8F99' : '#1A9C5B')
                .backgroundColor(this.deviceWords < 0 ? '#F0F1F3' : '#E8F7EE')
                .padding({ left: 8, right: 8, top: 2, bottom: 2 })
                .borderRadius(10)
                .margin({ left: 8 })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)
            Text('热点模式固定为 192.168.4.1；同一路由器时填设备 Words 页显示的 IP')
              .fontSize(12)
              .fontColor('#8A8F99')
              .margin({ top: 3 })
          }
          .alignItems(HorizontalAlign.Start)
          .width('100%')
          TextInput({ text: $$this.ip, placeholder: '192.168.4.1' })
            .height(42)
            .backgroundColor('#F5F6F8')
            .margin({ top: 10 })
            .onChange((v: string) => {
              this.ip = v;
            })
          Row({ space: 10 }) {
            Button('测试连接')
              .layoutWeight(1)
              .height(42)
              .fontSize(14)
              .backgroundColor('#EDF2FF')
              .fontColor('#2F6BFF')
              .enabled(!this.busy)
              .onClick(() => {
                this.testConn();
              })
            Button('校准设备时间')
              .layoutWeight(1)
              .height(42)
              .fontSize(14)
              .backgroundColor('#F0F1F3')
              .fontColor('#555B66')
              .enabled(!this.busy)
              .onClick(() => {
                this.syncTime();
              })
          }
          .width('100%')
          .margin({ top: 10 })
        }
        .width('100%')
        .padding(16)
        .backgroundColor('#FFFFFF')
        .borderRadius(14)

        Column() {
          this.cardTitle('词库', '本地 ' + this.localCount + ' 词 · ' + this.localWeeks + ' 周')
          Row({ space: 10 }) {
            Button(this.busy ? '上传中…' : '上传到设备')
              .layoutWeight(1)
              .height(44)
              .fontSize(15)
              .backgroundColor('#2F6BFF')
              .enabled(!this.busy)
              .onClick(() => {
                this.doUpload();
              })
            Button(this.busy ? '拉取中…' : '从设备拉取')
              .layoutWeight(1)
              .height(44)
              .fontSize(15)
              .backgroundColor('#EDF2FF')
              .fontColor('#2F6BFF')
              .enabled(!this.busy)
              .onClick(() => {
                this.doDownload();
              })
          }
          .width('100%')
          .margin({ top: 10 })

          Text('上传＝把手机词表合并后写入设备；拉取＝把设备词表下载到手机。')
            .fontSize(11)
            .fontColor('#B0B4BC')
            .margin({ top: 8 })
            .width('100%')
        }
        .width('100%')
        .padding(16)
        .backgroundColor('#FFFFFF')
        .borderRadius(14)

        Column() {
          this.cardTitle('单词发音包', '本地已生成 ' + this.pronLocal + ' 个')
          Row({ space: 8 }) {
            Button(this.busy && this.pronStage === '生成' ? '生成中…' : '生成')
              .layoutWeight(1)
              .height(44)
              .fontSize(15)
              .backgroundColor('#2F6BFF')
              .enabled(!this.busy)
              .onClick(() => {
                this.doPronGen();
              })
            Button(this.busy && this.pronStage === '上传' ? '上传中…' : '上传')
              .layoutWeight(1)
              .height(44)
              .fontSize(15)
              .backgroundColor('#EDF2FF')
              .fontColor('#2F6BFF')
              .enabled(!this.busy)
              .onClick(() => {
                this.doPronUp();
              })
            Button('测试')
              .layoutWeight(1)
              .height(44)
              .fontSize(15)
              .backgroundColor('#F0F1F3')
              .fontColor('#555B66')
              .enabled(!this.busy)
              .onClick(() => {
                this.doPronTest();
              })
          }
          .width('100%')
          .margin({ top: 10 })

          Text(this.pronStage.length > 0
            ? (this.pronStage + ' ' + this.pronDone + '/' + this.pronTotal + ' · ' + this.pronMsg)
            : this.pronMsg)
            .fontSize(12)
            .fontColor('#555B66')
            .width('100%')
            .margin({ top: 8 })

          if (this.pronTotal > 0) {
            Progress({ value: this.pronDone, total: this.pronTotal, type: ProgressType.Linear })
              .width('100%')
              .height(6)
              .margin({ top: 8 })
          }

          Text('生成＝下载到手机；上传＝传到设备周文件夹。都只处理缺失的。')
            .fontSize(11)
            .fontColor('#B0B4BC')
            .margin({ top: 8 })
            .width('100%')
        }
        .width('100%')
        .padding(16)
        .backgroundColor('#FFFFFF')
        .borderRadius(14)

        Column() {
          this.cardTitle('查词引擎：本地 ECDICT + DeepSeek',
            (this.dict.isReady() ? '离线词库已就绪' : '离线词库未安装') +
              ' · 缺音标/释义 ' + this.missing + ' 个')
          TextInput({ text: $$this.apiKey, placeholder: 'sk-...' })
            .type(InputType.Password)
            .height(42)
            .backgroundColor('#F5F6F8')
            .margin({ top: 10 })
            .onChange((v: string) => {
              this.apiKey = v;
            })
          Row({ space: 10 }) {
            Button('保存 Key')
              .layoutWeight(1)
              .height(40)
              .fontSize(14)
              .backgroundColor('#F0F1F3')
              .fontColor('#555B66')
              .enabled(!this.busy)
              .onClick(() => {
                this.saveKey();
              })
            Button('补全缺失')
              .layoutWeight(1)
              .height(40)
              .fontSize(14)
              .backgroundColor('#2F6BFF')
              .enabled(!this.busy)
              .onClick(() => {
                this.fillMissing();
              })
          }
          .width('100%')
          .margin({ top: 10 })
          Text('Key 只保存在本机应用内；一次最多补 10 个词，可重复点。新增单词时若释义为空也会自动查词。')
            .fontSize(11)
            .fontColor('#B0B4BC')
            .margin({ top: 10 })
        }
        .width('100%')
        .padding(16)
        .backgroundColor('#FFFFFF')
        .borderRadius(14)

        Column() {
          this.cardTitle('设备状态', this.deviceWords < 0 ? '尚未连接' : '已连接')
          Row() {
            Column() {
              Text(this.deviceWords < 0 ? '--' : '' + this.deviceWords)
                .fontSize(22)
                .fontWeight(FontWeight.Bold)
                .fontColor('#14171F')
              Text('设备词数').fontSize(11).fontColor('#8A8F99').margin({ top: 2 })
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)

            Column() {
              Text(this.deviceDate)
                .fontSize(16)
                .fontColor('#14171F')
              Text('设备日期').fontSize(11).fontColor('#8A8F99').margin({ top: 4 })
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)

            Column() {
              Text('' + this.localCount)
                .fontSize(22)
                .fontWeight(FontWeight.Bold)
                .fontColor('#14171F')
              Text('手机词数').fontSize(11).fontColor('#8A8F99').margin({ top: 2 })
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
          }
          .width('100%')
          .margin({ top: 12 })
        }
        .width('100%')
        .padding(16)
        .backgroundColor('#FFFFFF')
        .borderRadius(14)

        Column() {
          Row() {
            Text('日志')
              .fontSize(16)
              .fontWeight(FontWeight.Medium)
              .fontColor('#14171F')
            Blank()
            Text('清空')
              .fontSize(12)
              .fontColor('#2F6BFF')
              .onClick(() => {
                this.log = '';
              })
          }
          .width('100%')

          Text(this.log)
            .width('100%')
            .fontSize(11)
            .fontColor('#555B66')
            .margin({ top: 8 })
            .lineHeight(18)
        }
        .width('100%')
        .padding(16)
        .backgroundColor('#FFFFFF')
        .borderRadius(14)

        Text('协议：GET /ping · POST /upload（text/plain）· GET /words.txt · GET /setdate?d= · GET /time?epoch=')
          .fontSize(10)
          .fontColor('#B0B4BC')
          .width('100%')
          .textAlign(TextAlign.Center)
      }
      .width('100%')
      .padding({ left: 16, right: 16, bottom: 24 })
    }
    .width('100%')
    .height('100%')
    .scrollBar(BarState.Off)
  }
}
