import { common } from '@kit.AbilityKit';
import { promptAction } from '@kit.ArkUI';
import { Config } from '../model/Config';
import { WordStore } from '../model/WordStore';
import { PronPack } from '../model/PronPack';
import { PronPlayer } from '../model/PronPlayer';
import { Word, dateParts, mondayOf, todayStr, weekLabel, weekNoLabel } from '../model/Types';
import {
  buildQuiz,
  buildRecite,
  buildReciteQueue,
  pickQuiz,
  weekWords,
  weightedShuffle
} from '../model/Practice';

@Component
export struct PracticePage {
  @State mode: string = 'recite'; // recite | quiz | wrecite | wquiz
  @State weeks: string[] = [];
  @State week: string = '';
  @State running: boolean = false;
  @State finished: boolean = false;
  @State total: number = 0;
  @State pos: number = 0;
  @State answered: number = 0;
  @State know: number = 0;
  @State forgot: number = 0;
  @State revealed: boolean = false;
  @State curEn: string = '';
  @State curPh: string = '';
  @State curCn: string = '';
  @State curPass: number = 0;
  @State curDate: string = '';
  @State autoPron: boolean = false;
  @StorageLink('wordsVersion') @Watch('onWordsVersion') wordsVer: number = 0;

  private store: WordStore = new WordStore();
  private pack: PronPack = new PronPack();
  private player: PronPlayer = new PronPlayer();
  private words: Word[] = [];
  private queue: string[] = [];
  private quizPool: Word[] = [];
  private quizSeen: string[] = [];

  aboutToAppear(): void {
    const ctx = getContext(this) as common.UIAbilityContext;
    this.store.init(ctx);
    this.pack.init(ctx);
    this.autoPron = Config.loadAutoPron(ctx);
    this.reload();
  }

  private async speak(word: string): Promise<void> {
    if (word.length === 0) {
      return;
    }
    try {
      const path: string = await this.pack.ensureLocalFile(word);
      await this.player.playFile(path);
    } catch (e) {
      promptAction.showToast({ message: '发音失败，检查网络', duration: 2000 });
    }
  }

  onWordsVersion(): void {
    if (this.store.getPath().length === 0 || this.running) {
      return;
    }
    this.reload();
  }

  private reload(): void {
    this.words = this.store.load();
    const set = new Set<string>();
    for (let i = 0; i < this.words.length; i++) {
      set.add(mondayOf(this.words[i].date));
    }
    set.add(mondayOf(todayStr()));
    const arr: string[] = [];
    set.forEach((v: string) => {
      arr.push(v);
    });
    arr.sort((a: string, b: string) => a < b ? 1 : (a > b ? -1 : 0));
    this.weeks = arr;
    if (this.week === '' || arr.indexOf(this.week) < 0) {
      this.week = arr.length > 0 ? arr[0] : '';
    }
  }

  private numberedWeeks(): string[] {
    return this.weeks.filter((m: string) => {
      for (let i = 0; i < this.words.length; i++) {
        if (mondayOf(this.words[i].date) === m) {
          return true;
        }
      }
      return false;
    });
  }

  private weekChip(mon: string): string {
    const base: string = mon === mondayOf(todayStr()) ? '本周' : weekLabel(mon);
    return weekNoLabel(mon, this.numberedWeeks()) + ' ' + base;
  }

  private find(en: string): Word | null {
    for (let i = 0; i < this.words.length; i++) {
      if (this.words[i].en === en) {
        return this.words[i];
      }
    }
    return null;
  }

  private setCurrent(en: string): void {
    this.curEn = en;
    const w = this.find(en);
    this.curPh = w === null ? '' : w.ph;
    this.curCn = w === null ? '' : w.cn;
    this.curPass = w === null ? 0 : w.pass;
    this.curDate = w === null ? '' : w.date;
    if (this.autoPron && en.length > 0) {
      this.speak(en);
    }
  }

  private toggleAutoPron(on: boolean): void {
    this.autoPron = on;
    const ctx = getContext(this) as common.UIAbilityContext;
    Config.saveAutoPron(ctx, on);
    if (on && this.curEn.length > 0 && this.running) {
      this.speak(this.curEn);
    }
  }

  private toast(msg: string): void {
    promptAction.showToast({ message: msg, duration: 2000 });
  }

  private modeName(): string {
    if (this.mode === 'recite') {
      return '背诵';
    }
    if (this.mode === 'quiz') {
      return '检测';
    }
    if (this.mode === 'wrecite') {
      return '周背诵';
    }
    return '周检测';
  }

  private isWeekMode(): boolean {
    return this.mode === 'wrecite' || this.mode === 'wquiz';
  }

  private start(): void {
    this.reload();
    if (this.words.length === 0) {
      this.toast('词库是空的，先同步或添加单词');
      return;
    }
    if (this.isWeekMode() && this.week === '') {
      this.toast('先选一周');
      return;
    }

    this.know = 0;
    this.forgot = 0;
    this.answered = 0;
    this.pos = 0;
    this.finished = false;
    this.revealed = false;

    if (this.mode === 'recite' || this.mode === 'wrecite') {
      const pool = this.mode === 'recite' ? buildRecite(this.words) : weekWords(this.words, this.week);
      if (pool.length === 0) {
        this.toast('这一轮没有可背的词（21 天内 / 该周）');
        return;
      }
      this.queue = this.mode === 'recite' ? buildReciteQueue(pool) : weightedShuffle(pool);
      this.total = this.queue.length;
      this.setCurrent(this.queue[0]);
      this.running = true;
      return;
    }

    this.quizPool = this.mode === 'quiz' ? buildQuiz(this.words) : weekWords(this.words, this.week);
    if (this.quizPool.length === 0) {
      this.toast(this.mode === 'quiz' ? '没有可检测的词（21 天内且 pass≤3）' : '这一周没有词');
      return;
    }
    this.quizSeen = [];
    this.total = this.quizPool.length;
    const first = pickQuiz(this.quizPool, this.quizSeen);
    if (first === '') {
      this.toast('没有可检测的词');
      return;
    }
    this.quizSeen.push(first);
    this.setCurrent(first);
    this.running = true;
  }

  private stop(): void {
    this.running = false;
    this.finished = false;
    this.queue = [];
    this.quizSeen = [];
    this.reload();
  }

  private finish(): void {
    this.running = false;
    this.finished = true;
  }

  private reciteNext(): void {
    if (this.pos + 1 >= this.queue.length) {
      this.finish();
      return;
    }
    this.pos++;
    this.setCurrent(this.queue[this.pos]);
  }

  private recitePrev(): void {
    if (this.pos <= 0) {
      return;
    }
    this.pos--;
    this.setCurrent(this.queue[this.pos]);
  }

  private pickNextQuiz(): void {
    const en = pickQuiz(this.quizPool, this.quizSeen);
    if (en === '') {
      this.finish();
      return;
    }
    this.quizSeen.push(en);
    this.setCurrent(en);
    this.revealed = false;
    this.answered++;
  }

  private answer(ok: boolean): void {
    const w = this.find(this.curEn);
    if (w === null) {
      this.finish();
      return;
    }
    if (ok) {
      w.pass = w.pass >= 250 ? 250 : w.pass + 1;
      w.recent = 0;
      this.know++;
    } else {
      w.pass = 0;
      // 与固件一致：只有周检测写 recent
      if (this.mode === 'wquiz') {
        w.recent = 1;
      }
      this.forgot++;
    }
    this.store.save(this.words);
    const v = AppStorage.get<number>('wordsVersion');
    AppStorage.setOrCreate<number>('wordsVersion', (v === undefined ? 0 : v) + 1);
    this.curPass = w.pass;
    this.pickNextQuiz();
  }

  private backFromResult(): void {
    this.finished = false;
    this.reload();
  }

  @Builder
  modeChip(id: string, label: string) {
    Text(label)
      .fontSize(13)
      .fontColor(this.mode === id ? Color.White : '#555B66')
      .backgroundColor(this.mode === id ? '#2F6BFF' : '#FFFFFF')
      .padding({ left: 14, right: 14, top: 8, bottom: 8 })
      .borderRadius(16)
      .margin({ right: 8 })
      .onClick(() => {
        this.mode = id;
      })
  }

  build() {
    Column() {
      Row() {
        Column() {
          Text('练习')
            .fontSize(26)
            .fontWeight(FontWeight.Bold)
            .fontColor('#14171F')
          Text('和 CYD 同源的背诵 / 检测逻辑')
            .fontSize(12)
            .fontColor('#8A8F99')
            .margin({ top: 4 })
        }
        .alignItems(HorizontalAlign.Start)
        Blank()
      }
      .width('100%')
      .padding({ left: 20, right: 20, top: 14, bottom: 10 })

      if (!this.running && !this.finished) {
        Column() {
          Text('模式').fontSize(12).fontColor('#8A8F99').width('100%')
          Row() {
            this.modeChip('recite', '背诵')
            this.modeChip('quiz', '检测')
            this.modeChip('wrecite', '周背诵')
            this.modeChip('wquiz', '周检测')
          }
          .width('100%')
          .margin({ top: 8 })

          Row() {
            Row() {
              Image($r('sys.media.ohos_ic_public_sound'))
                .width(16)
                .height(16)
                .fillColor('#2F6BFF')
                .objectFit(ImageFit.Contain)
              Text('自动发音')
                .fontSize(13)
                .fontColor('#333333')
                .margin({ left: 6 })
            }
            Blank()
            Toggle({ type: ToggleType.Switch, isOn: this.autoPron })
              .selectedColor('#2F6BFF')
              .onChange((on: boolean) => {
                this.toggleAutoPron(on);
              })
          }
          .width('100%')
          .margin({ top: 14 })

          if (this.isWeekMode()) {
            Text('选周').fontSize(12).fontColor('#8A8F99').width('100%').margin({ top: 18 })
            Scroll() {
              Row({ space: 8 }) {
                ForEach(this.weeks, (mon: string) => {
                  Text(this.weekChip(mon))
                    .fontSize(12)
                    .fontColor(this.week === mon ? Color.White : '#555B66')
                    .backgroundColor(this.week === mon ? '#2F6BFF' : '#FFFFFF')
                    .padding({ left: 12, right: 12, top: 6, bottom: 6 })
                    .borderRadius(14)
                    .onClick(() => {
                      this.week = mon;
                    })
                }, (mon: string) => mon)
              }
            }
            .scrollable(ScrollDirection.Horizontal)
            .scrollBar(BarState.Off)
            .width('100%')
            .height(40)
            .margin({ top: 6 })
          }

          Text(this.mode === 'quiz'
            ? '规则：21 天内且 pass≤3，按「越不熟越常出」加权抽词；先点 SHOW，再自评。'
            : (this.mode === 'recite'
              ? '规则：21 天内的词加权洗牌，本周词出现两次；只翻阅，不计分。'
              : '规则：该周全部词加权洗牌；周检测会更新 pass，周背诵只浏览。'))
            .fontSize(11)
            .fontColor('#B0B4BC')
            .width('100%')
            .margin({ top: 16 })
            .lineHeight(17)

          Button('开始练习')
            .width('100%')
            .height(48)
            .fontSize(16)
            .backgroundColor('#2F6BFF')
            .margin({ top: 20 })
            .onClick(() => {
              this.start();
            })
        }
        .width('calc(100% - 32vp)')
        .padding(18)
        .backgroundColor('#FFFFFF')
        .borderRadius(16)
        .margin({ left: 16, right: 16 })
      }

      if (this.running) {
        Column() {
          Row() {
            Text(this.modeName() + ' · ' + (this.isWeekMode() ? (weekNoLabel(this.week, this.numberedWeeks()) + ' ' + weekLabel(this.week)) : '全部'))
              .fontSize(12)
              .fontColor('#8A8F99')
            Blank()
            Text(this.mode === 'recite' || this.mode === 'wrecite'
              ? (this.pos + 1) + '/' + this.total
              : this.answered + '/' + this.total)
              .fontSize(12)
              .fontColor('#2F6BFF')
            Text('结束')
              .fontSize(12)
              .fontColor('#D93025')
              .margin({ left: 14 })
              .onClick(() => {
                this.stop();
              })
          }
          .width('100%')

          Column() {
            Row() {
              Text(this.curEn)
                .fontSize(32)
                .fontWeight(FontWeight.Medium)
                .fontColor('#14171F')
              Row() {
                Image($r('sys.media.ohos_ic_public_sound'))
                  .width(20)
                  .height(20)
                  .fillColor('#2F6BFF')
                  .objectFit(ImageFit.Contain)
              }
              .width(40)
              .height(40)
              .justifyContent(FlexAlign.Center)
              .backgroundColor('#EDF2FF')
              .borderRadius(20)
              .margin({ left: 12 })
              .onClick(() => {
                this.speak(this.curEn);
              })
            }
            .margin({ top: 40 })
            .alignItems(VerticalAlign.Center)

            if (this.revealed || this.mode === 'recite' || this.mode === 'wrecite') {
              Text(this.curPh)
                .fontSize(15)
                .fontColor('#2F6BFF')
                .margin({ top: 12 })
              Text(this.curCn)
                .fontSize(16)
                .fontColor('#333333')
                .textAlign(TextAlign.Center)
                .margin({ top: 14 })
                .padding({ left: 10, right: 10 })
              Text('pass=' + this.curPass + '   ' + this.curDate)
                .fontSize(11)
                .fontColor('#B0B4BC')
                .margin({ top: 18 })
            } else {
              Text('先自己回忆，再点 SHOW')
                .fontSize(13)
                .fontColor('#B0B4BC')
                .margin({ top: 28 })
            }
          }
          .layoutWeight(1)
          .width('100%')
          .justifyContent(FlexAlign.Start)

          if (this.mode === 'recite' || this.mode === 'wrecite') {
            Row({ space: 12 }) {
              Button('上一词')
                .layoutWeight(1)
                .height(46)
                .fontSize(15)
                .backgroundColor('#F0F1F3')
                .fontColor('#555B66')
                .onClick(() => {
                  this.recitePrev();
                })
              Button(this.pos + 1 >= this.total ? '完成' : '下一词')
                .layoutWeight(1)
                .height(46)
                .fontSize(15)
                .backgroundColor('#2F6BFF')
                .onClick(() => {
                  this.reciteNext();
                })
            }
            .width('100%')
            .margin({ bottom: 20 })
          } else if (!this.revealed) {
            Button('SHOW')
              .width('100%')
              .height(50)
              .fontSize(17)
              .backgroundColor('#2F6BFF')
              .margin({ bottom: 20 })
              .onClick(() => {
                this.revealed = true;
              })
          } else {
            Row({ space: 12 }) {
              Button('忘记了')
                .layoutWeight(1)
                .height(50)
                .fontSize(16)
                .backgroundColor('#FFECEC')
                .fontColor('#D93025')
                .onClick(() => {
                  this.answer(false);
                })
              Button('认识')
                .layoutWeight(1)
                .height(50)
                .fontSize(16)
                .backgroundColor('#D8F5E3')
                .fontColor('#1F8A4C')
                .onClick(() => {
                  this.answer(true);
                })
            }
            .width('100%')
            .margin({ bottom: 20 })
          }
        }
        .width('calc(100% - 32vp)')
        .layoutWeight(1)
        .padding(18)
        .backgroundColor('#FFFFFF')
        .borderRadius(16)
        .margin({ left: 16, right: 16 })
      }

      if (this.finished) {
        Column() {
          Text('这一轮结束')
            .fontSize(20)
            .fontWeight(FontWeight.Bold)
            .fontColor('#14171F')
          if (this.mode === 'recite' || this.mode === 'wrecite') {
            Text('浏览了 ' + this.total + ' 个词')
              .fontSize(14)
              .fontColor('#555B66')
              .margin({ top: 12 })
          } else {
            Text('认识 ' + this.know + ' · 忘记 ' + this.forgot)
              .fontSize(14)
              .fontColor('#555B66')
              .margin({ top: 12 })
            Text('pass 已写回手机词库，同步时会累加到设备')
              .fontSize(11)
              .fontColor('#B0B4BC')
              .margin({ top: 6 })
          }
          Row({ space: 12 }) {
            Button('返回')
              .layoutWeight(1)
              .height(46)
              .backgroundColor('#F0F1F3')
              .fontColor('#555B66')
              .onClick(() => {
                this.backFromResult();
              })
            Button('再来一轮')
              .layoutWeight(1)
              .height(46)
              .backgroundColor('#2F6BFF')
              .onClick(() => {
                this.finished = false;
                this.start();
              })
          }
          .width('100%')
          .margin({ top: 24 })
        }
        .width('calc(100% - 32vp)')
        .padding(22)
        .backgroundColor('#FFFFFF')
        .borderRadius(16)
        .margin({ left: 16, right: 16, top: 10 })
      }
    }
    .width('100%')
    .height('100%')
    .alignItems(HorizontalAlign.Start)
  }
}
