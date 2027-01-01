import { WordPage } from './WordPage';
import { PracticePage } from './PracticePage';
import { SyncPage } from './SyncPage';

@Entry
@Component
struct Index {
  @State tab: number = 0;

  @Builder
  tabBar(title: string, index: number) {
    Column() {
      Text(title)
        .fontSize(13)
        .fontWeight(this.tab === index ? FontWeight.Medium : FontWeight.Normal)
        .fontColor(this.tab === index ? '#2F6BFF' : '#8A8F99')
      Divider()
        .width(18)
        .strokeWidth(2)
        .color(this.tab === index ? '#2F6BFF' : '#00000000')
        .margin({ top: 4 })
    }
    .width('100%')
    .height(52)
    .justifyContent(FlexAlign.Center)
  }

  build() {
    Column() {
      Tabs({ barPosition: BarPosition.End, index: this.tab }) {
        TabContent() {
          WordPage()
        }
        .tabBar(this.tabBar('词库', 0))

        TabContent() {
          PracticePage()
        }
        .tabBar(this.tabBar('练习', 1))

        TabContent() {
          SyncPage()
        }
        .tabBar(this.tabBar('同步', 2))
      }
      .barHeight(52)
      .barMode(BarMode.Fixed)
      .onChange((index: number) => {
        this.tab = index;
      })
      .layoutWeight(1)
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#F5F6F8')
  }
}
