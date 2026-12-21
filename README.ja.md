# FudoEngine

[English](README.md) | 日本語

Fudo は、水・風・熱・地形などの自然現象を、共通のセル格子上で扱うリアルタイムシミュレーションエンジンです。
目指しているのは、単純な仕組み同士が影響し合い、予想だにしない結果が生まれる世界です。

たとえば、森林火災によって上昇気流が生まれ、風向きが変わることで火の広がり方も変化する。
あるいは、雨が地形を削り、川の流れが変わる、といったことです。

名前は、日本語の「風土」から取りました。その土地の気候や大地を表す言葉で、風と土の字で書きます。

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*ダムが開き、水が浮いている箱や丸太をプールの外へ運び出します。
プールや壁、岩は Unreal Engine の通常のメッシュで、Fudo の地形に取り込んでいます。
水は事前に計算されたアニメーションではありません。
Fudo が水の流れる先を計算しているため、ゲーム中に地形を掘ったり盛ったりすると、流れる向きも変わります。*

> **ステータス：開発初期段階です。**  
> 現在、地形・地表の水・風がコアと Unreal Engine プラグインの両方で動作し、Niagara の粒子にも情報を渡せます。
> 現時点でリリースは存在せず、API は予告なく変更されます。

## Fudo とは

Fudo は、世界の状態を計算してゲームに渡します。その状態をどのように描画するかは、ゲーム側に委ねられています。
Fudo 自身が備えている描画機能は、デバッグ表示のみです。

- **すべてを1つの格子で。** 地形・水・風は、原点を共有する格子上のセルとして扱われます。
  そのため、それぞれが互いの状態を参照できます。水は地形の上を流れ、地形は風をさえぎります。
- **状況に反応する。** 地形を掘る・盛る、ダムを開ける、水源を追加するといった変化が、ゲーム中のシミュレーション結果に反映されます。あらかじめフローマップに焼き込んでおく必要はありません。
- **コア** は、ゲームエンジンに依存しない C++20 のコードで構成されています。CMake でビルドとテストを行います。
- **Unreal Engine プラグイン** は、コアと Unreal Engine を接続します。単位や設定、レベルの取り込み、マテリアル、物理、Niagara、デバッグ表示などを受け持ちます。

## 今できること

| | コア | Unreal Engine プラグイン |
|---|---|---|
| **地形** | 物質のセルをチャンク単位で管理。何かが配置された場所にだけチャンクを生成<br>セルを部分的に埋められるため、地面を小さな段差で表現できる<br>編集内容をコマンドとして蓄積し、一定の刻みで適用<br>線分に沿ってセルを選択 | ランドスケープやスタティックメッシュを地形に取り込む（`AFudoCaptureArea`）<br>エディタ上でベイクする（`AFudoBakedTerrain`）<br>DataTable で物質を定義 |
| **水** | 地表を流れ、地形を掘ったり盛ったりすると、その変化に沿って流れ方も変わる<br>削除するまで継続する水源と排水口 | 水の範囲（`AFudoWaterArea`）。C++ と Blueprint から水の状態を読み書きする（`UFudoWater`）<br>マテリアル用のテクスチャ（`UFudoWaterParametersComponent`、`FudoWater.ush`）<br>物理オブジェクトを浮かせる（`UFudoBuoyancyComponent`） |
| **風** | 空気の状態を均す3D格子と、環境風<br>地形が面ごとに風をさえぎるため、薄い壁でも風を止められる<br>指定した範囲内の風を、目標速度へ近づける力 | 風の範囲（`AFudoWindArea`）。C++ と Blueprint から風の状態を読み書きする（`UFudoWind`） |
| **粒子** | | 水と風の情報を Niagara のシステムに渡す（`UFudoNiagaraParametersComponent`） |
| **ツール** | 変更されたチャンクを追跡し、読み取り側が変更箇所だけを更新できる | 地形・水・水の流れ・風のデバッグ表示<br>ステップ内の各処理にかかった時間を `stat Fudo` と Unreal Insights で確認 |

## Unreal Engine で試す

プラグインは、フォルダ内にコアのソースコードを必要とするため、このリポジトリ単体ではビルドできません。

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) は、コアとプラグインを組み合わせるスクリプトを含む Unreal Engine 5.9 のプロジェクトです。

Fudo を試すには、こちらが最も簡単です。現時点では Windows（Win64）のみ対応しています。

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*サンプルのデフォルトレベル：岩の間を曲がりながら流れる川を、葉が流れていきます。葉は Niagara のシステムで表現されており、Fudo から水の情報を取得しています。*

## ドキュメント

| 題材 | 使い方 | 仕組み |
|---|---|---|
| 地形 | [地形の使い方](docs/terrain/Usage.ja.md) | |
| 水 | [水の使い方](docs/water/Usage.ja.md) | [水の仕組み](docs/water/HowItWorks.ja.md) |
| 風 | [風の使い方](docs/wind/Usage.ja.md) | [風の仕組み](docs/wind/HowItWorks.ja.md) |
| Niagara | [Niagaraでの水と風の使い方](docs/niagara/Usage.ja.md) | |
| デバッグ表示 | [地形、水、風を見る](docs/debug/Usage.ja.md) | |
| プロファイリング | [時間がどこにかかっているかを測る](docs/profiling/Usage.ja.md) | |

## 今後の予定

1. 熱・上昇気流・火
2. 雨と侵食

## コアのビルド

CMake 3.25 以降、C++20 対応コンパイラ、Ninja（Windows）または Make（Linux）が必要です。Catch2 は構成時にダウンロードされます。

```bash
cmake --preset msvc-dev
cmake --build --preset msvc-dev
ctest --preset msvc-dev
```

| プリセット | 用途 |
|---|---|
| `msvc-dev` | Windows での開発 |
| `msvc-ue-compat` | MSVC で Unreal Engine に近いコンパイラ設定を使用 |
| `clang-ue-compat` | Linux の Clang で Unreal Engine に近いコンパイラ設定を使用 |
| `clang-asan-ubsan` | Linux の Clang で AddressSanitizer と UndefinedBehaviorSanitizer を有効化 |

MSVC のプリセットは、Developer PowerShell から実行するか、Visual Studio でフォルダを開いて使用します。

## フォルダ構成

| フォルダ | 内容 |
|---|---|
| `Libraries/FudoCore` | 座標、チャンク分割された格子、変更の追跡、コマンドキュー、物質 |
| `Libraries/FudoSim` | シミュレーション：地表を流れる水と風 |
| `Libraries/FudoTerrain` | 地形、その編集コマンド、バイト列による保存 |
| `Libraries/FudoWorld` | ホスト側が利用する入口：各モジュールの生成、ステップ単位での更新、モジュール間の変更の受け渡し |
| `Integrations/Unreal/Fudo` | Unreal Engine プラグイン |
| `tests` | コアのテスト（Catch2） |
| `docs` | 各機能の使い方と仕組みを説明するドキュメント |

依存関係は一方向で、下位のモジュールに向かいます。  
`FudoWorld` は `FudoSim` と `FudoTerrain` を使用し、これらはすべて `FudoCore` を使用します。`FudoSim` と `FudoTerrain` は互いに依存していません。

## ライセンス

[MIT](LICENSE)ライセンスの下で公開されています。  
サードパーティソフトウェアについては [THIRD_PARTY_LICENSE](THIRD_PARTY_LICENSE) を参照してください。
