# FudoEngine

[English](README.md) | 日本語

Fudo は、水・風・熱・地形を、共通のセルの格子で扱うリアルタイムシミュレーションエンジンです。
目指しているのは、単純な仕組み同士が影響し合い、誰も書いていない結果が生まれる世界です。
たとえば、森林火災が上昇気流を生み、風の向きと火の広がる向きを変える。
あるいは、雨が地形を削り、川の流れが変わる、といったことです。

名前は日本語の「風土」から取りました。その土地の気候と大地を表す言葉で、風と土の字で書きます。

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*ダムが開き、水が、浮いている箱と丸太をプールの外へ運び出します。
プール、壁、岩は Unreal Engine のふつうのメッシュで、Fudo の地形に取り込んでいます。
水はアニメーションではありません。Fudo が流れる先を計算しているので、ゲーム中に地形を掘ったり盛ったりすると、別の向きに流れます。*

> **ステータス：開発の初期段階です。** 学習と設計の組み立てのための個人のプロジェクトです。
> 今のところ、地形、地表の水、風が、コアと Unreal のプラグインで動き、Niagara の粒子にも渡せます。
> API は予告なく変わります。リリースはありません。

## Fudo とは

Fudo は、世界の状態を計算して、ゲームに渡します。その状態をどう描くかは、ゲームが決めます。
Fudo 自身が持っている描画は、デバッグ表示だけです。

- **すべてを1つの格子で。** 地形、水、風は、原点が共通の格子のセルです。
  そのため、それぞれが互いを読めます。水は地形の上を流れ、地形は風をさえぎります。
- **状況に反応する。** 掘る、盛る、ダムを開ける、水の湧き出しを足す、といった変化が、ゲーム中に結果を変えます。フローマップに焼き込んだものはありません。
- **コア**は、どのゲームエンジンにも依存しない、素の C++20 です。CMake でビルドとテストをします。
- **Unreal のプラグイン**は、コアを Unreal Engine につなぎます。単位、設定、レベルの取り込み、マテリアル、物理、Niagara、デバッグ表示を受け持ちます。

## 今できること

| | コア | Unreal のプラグイン |
|---|---|---|
| **地形** | 物質のセルをチャンクに持つ。チャンクは何かを置いたところにだけ作る<br>セルを途中まで埋められるので、地面が小さな段で上がる<br>編集はコマンドとして積み、決まった刻みで適用する<br>線分に沿ってセルを選ぶ | ランドスケープとスタティックメッシュを地形に取り込む（`AFudoCaptureArea`）<br>エディタでベイクする（`AFudoBakedTerrain`）<br>物質を DataTable で定義する |
| **水** | 地表を流れ、地形を掘ったり盛ったりすると、それに沿う<br>取り除くまで続く、水の湧き出しと排水 | 水の範囲（`AFudoWaterArea`）。C++ と Blueprint から読み書きする（`UFudoWater`）<br>マテリアル用のテクスチャ（`UFudoWaterParametersComponent`、`FudoWater.ush`）<br>物理の体を浮かせる（`UFudoBuoyancyComponent`） |
| **風** | 空気を均す 3D の格子と、環境の風<br>地形が面ごとにさえぎるので、薄い壁でも止まる<br>箱の中の風を、ある速さへ引く力 | 風の範囲（`AFudoWindArea`）。C++ と Blueprint から読み書きする（`UFudoWind`） |
| **粒子** | | 水と風を Niagara のシステムに渡す（`UFudoNiagaraParametersComponent`） |
| **ツール** | 変わったチャンクの追跡。読む側は変わったところだけを更新できる | 地形、水とその流れ、風のデバッグ表示<br>ステップの各部分の時間を `stat Fudo` と Unreal Insights で見る |

## Unreal Engine で試す

プラグインは、フォルダの中にコアのソースが必要なので、このリポジトリからそのままではビルドできません。
[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) は、この2つを組み合わせるスクリプトを持つ、Unreal Engine 5.9 のプロジェクトです。
Fudo を試すには、これがいちばん簡単です。今のところ、Windows（Win64）だけに対応しています。

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*サンプルのデフォルトのレベル：岩のあいだを曲がりながら流れる川を、葉が流れていきます。葉は Niagara のシステムで、水を Fudo から読んでいます。*

## ドキュメント

| 題材 | 使い方 | 仕組み |
|---|---|---|
| 水 | [水の使い方](docs/water/Usage.ja.md) | [水の仕組み](docs/water/HowItWorks.ja.md) |
| デバッグ表示 | [地形、水、風を見る](docs/debug/Usage.ja.md) | |
| プロファイリング | [時間がどこにかかっているかを測る](docs/profiling/Usage.ja.md) | |

## 予定

1. 熱、上昇気流、火
2. 雨と侵食

## コアのビルド

CMake 3.25 以降、C++20 のコンパイラ、Ninja（Windows）または Make（Linux）が必要です。Catch2 は、構成するときにダウンロードします。

```
cmake --preset msvc-dev
cmake --build --preset msvc-dev
ctest --preset msvc-dev
```

| プリセット | 用途 |
|---|---|
| `msvc-dev` | Windows での開発 |
| `msvc-ue-compat` | MSVC で、Unreal に近いコンパイラの設定 |
| `clang-ue-compat` | Linux の Clang で、Unreal に近いコンパイラの設定 |
| `clang-asan-ubsan` | Linux の Clang で、アドレスと未定義動作のサニタイザーを有効にする |

MSVC のプリセットは、Developer PowerShell から実行するか、Visual Studio でフォルダを開いて使います。

## フォルダの構成

| フォルダ | 中身 |
|---|---|
| `Libraries/FudoCore` | 座標、チャンクに分けた格子、変更の追跡、コマンドのキュー、物質 |
| `Libraries/FudoSim` | シミュレーション：地表を流れる水と、風 |
| `Libraries/FudoTerrain` | 地形、その編集のコマンド、バイト列での保存 |
| `Libraries/FudoWorld` | ホストが使う入口：モジュールを作り、ステップごとに進め、モジュールのあいだで変更を渡す |
| `Integrations/Unreal/Fudo` | Unreal Engine のプラグイン |
| `tests` | コアのテスト（Catch2） |
| `docs` | ドキュメント：それぞれの部分の使い方と、仕組み |

依存は下向きだけです。`FudoWorld` は `FudoSim` と `FudoTerrain` を使い、すべてが `FudoCore` を使います。`FudoSim` と `FudoTerrain` は互いを知りません。

## ライセンス

[MIT](LICENSE)。サードパーティのソフトウェアは [THIRD_PARTY_LICENSE](THIRD_PARTY_LICENSE) にあります。
