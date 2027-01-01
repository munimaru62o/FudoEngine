# FudoEngine

[English](README.md) | 日本語

Fudo は、水・風・熱・地形などの自然現象を共通のセルグリッド上で扱うリアルタイムシミュレーションエンジンです。  
目指しているのは、シンプルなシステム同士が影響し合い、誰も予想しなかった結果を生み出す世界です。  
たとえば、山火事が生んだ上昇気流で風向きや火の広がる方向が変わったり、長雨で地形が削られて川の流れが変わったりといった現象です。

名前の由来は日本語の「**風土**（ふうど）」であり、風と土の文字が当てられた、その土地の気候や大地を表す言葉です。

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*ダムが開くと、水が浮かぶ箱や丸太をプールから押し流します。  
プールや壁、岩は Unreal Engine 上の通常のメッシュであり、Fudo の地形に変換されています。  
水は事前計算されたアニメーションではなく、Fudo が流れを計算しているため、ゲーム実行中に地形を掘ったり盛ったりすると流れ方も変わります。*

> **ステータス：初期開発段階**  
> 現在のところ、コアおよび Unreal Engine プラグインにおいて地形・表層水・風が動作し、Niagara パーティクルにも連携できます。  
> 最初のリリースである [0.1.0](https://github.com/munimaru62o/FudoEngine/releases/tag/v0.1.0) は、Windows（Win64）上の Unreal Engine 5.9 向けです。API はリリース間でも予告なく変更されます。

## 概要

Fudo はワールドの状態を計算してゲーム側に渡します。その状態を描画するのはゲーム側の役割です。  
Fudo 自身が持つ描画機能は、デバッグビューのみです。

- **すべてに共通する 1 つのグリッド：** 地形・水・風は共通の原点を持つグリッド上のセルとして扱われるため、各要素が互いを参照できます（水が地形の上を流れ、地形が風を遮ります）。
- **リアルタイムに反応する：** 掘削、建築、ダムの開放、ソースの追加などを行うと、ゲーム実行中でも結果が変化します。フローマップなどに事前ベイクされることはありません。
- **コア** は特定のゲームエンジンに依存しない純粋な C++20 で記述されており、CMake でビルド・テストされます。
- **Unreal Engine プラグイン** はコアを Unreal Engine に適合させます（単位、設定、レベルのキャプチャ、マテリアル、物理演算、Niagara、デバッグビューなど）。

## 現在の実装状況

| | コア | Unreal Engine プラグイン |
|---|---|---|
| **地形** | チャンク内のマテリアルセル（何かが配置された場所のみ生成）<br>セルごとの埋まり具合により、地面が細かい段差で上昇<br>固定ステップで適用されるコマンドとしての編集<br>線分に沿ったセルの取得 | ランドスケープとスタティックメッシュの地形へのキャプチャ（`AFudoCaptureArea`）<br>エディタでのベイク（`AFudoBakedTerrain`）<br>DataTable からのマテリアル定義 |
| **水** | 表面を流れ、掘削や建築に応じて地形に追従<br>削除されるまで維持されるソースとドレイン | 水のエリア（`AFudoWaterArea`）、C++ およびブループリントからの読み取りと変更（`UFudoWater`）<br>マテリアル用テクスチャ（`UFudoWaterParametersComponent`、`FudoWater.ush`）<br>ソースとドレインのコンポーネント（`UFudoWaterSourceComponent`、`UFudoWaterDrainComponent`）<br>浮力のある物理ボディ（`UFudoBuoyancyComponent`） |
| **風** | 空気を均一に保つ 3D グリッドと環境風<br>地形によって面ごとに遮られるため、薄い壁でも止まる<br>ボックス内の速度へ引き寄せる力 | ウィンドエリア（`AFudoWindArea`）、C++ およびブループリントからの読み取りと変更（`UFudoWind`）<br>扇風機などの力のコンポーネント（`UFudoWindForceComponent`） |
| **パーティクル** | | Niagara システム向けの水と風のパラメータ連携（`UFudoNiagaraParametersComponent`） |
| **ツール** | 変更されたチャンクの追跡により、リーダー（読み取り側）は変更分のみを更新 | 地形・水とその流れ・風のデバッグビュー<br>`stat Fudo` および Unreal Insights でのステップ内各処理の所要時間計測 |

## Unreal Engine で試す

プラグインは自身のフォルダ内にコアのソースコードを必要とするため、このリポジトリ単体からはそのままビルドできません。  
[Releases](https://github.com/munimaru62o/FudoEngine/releases) ページのプラグインの zip（`Fudo-<バージョン>.zip`）には両者がまとめて入っているため、C++ プロジェクトの `Plugins` フォルダに展開して使えます。  
GitHub がリリースごとに自動で付ける「Source code」はそのままプラグインとしては使えないので注意してください。  
[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) は Fudo の各機能を示すレベルを備えた Unreal Engine 5.9 プロジェクトであり、Fudo の動きを見る最も簡単な方法です。現在サポートされているのは Windows（Win64）のみです。  
サンプルの試し方と、自分のプロジェクトへの Fudo の追加については、[セットアップガイド](docs/GettingStarted.ja.md) を参照してください。

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*サンプルのデフォルトレベル：岩の間を蛇行する川を葉っぱが流れ落ちていきます（Niagara システムが Fudo から状態を読み取り）。*

## ドキュメント

| トピック | 使い方 | 仕組み |
|---|---|---|
| 最初に読む | [セットアップガイド](docs/GettingStarted.ja.md) | [Fudo の仕組み](docs/HowItWorks.ja.md) |
| グリッド | | [グリッドの仕組み](docs/grid/HowItWorks.ja.md) |
| 地形 | [地形の使い方](docs/terrain/Usage.ja.md) | [地形の仕組み](docs/terrain/HowItWorks.ja.md) |
| 水 | [水の使い方](docs/water/Usage.ja.md) | [水の仕組み](docs/water/HowItWorks.ja.md) |
| 風 | [風の使い方](docs/wind/Usage.ja.md) | [風の仕組み](docs/wind/HowItWorks.ja.md) |
| 描画 | [マテリアルを使った水の描画](docs/water/Usage.ja.md#水の描画)<br>[Niagara での水と風の使い方](docs/niagara/Usage.ja.md) | [水の描画の仕組み](docs/drawing/HowItWorks.ja.md) |
| デバッグビュー | [デバッグビュー](docs/debug/Usage.ja.md) | |
| プロファイリング | [処理時間の計測](docs/profiling/Usage.ja.md) | |

## 今後の予定

1. 熱・上昇気流・火
2. 雨と浸食

## コアのビルド方法

CMake 3.25 以降、C++20 対応コンパイラ、および Ninja（Windows）または Make（Linux）が必要です。構成時に Catch2 がダウンロードされます。

```
cmake --preset msvc-dev
cmake --build --preset msvc-dev
ctest --preset msvc-dev
```

| プリセット | 用途 |
|---|---|
| `msvc-dev` | Windows での開発 |
| `msvc-ue-compat` | Unreal に近いコンパイラ設定での MSVC |
| `clang-ue-compat` | Unreal に近いコンパイラ設定での Linux 上の Clang |
| `clang-asan-ubsan` | アドレスサニタイザおよび未定義動作サニタイザを有効にした Linux 上の Clang |

MSVC プリセットは Developer PowerShell から実行するか、Visual Studio でフォルダを開いて実行してください。

## ディレクトリ構成

| フォルダ | 内容 |
|---|---|
| `Libraries/FudoCore` | 座標、チャンク分割グリッド、変更追跡、コマンドキュー、マテリアル |
| `Libraries/FudoTerrain` | 地形、編集コマンド、バイト列としてのシリアライズ／保存 |
| `Libraries/FudoWater` | 水：地表、橋の下、トンネルの中の流れ |
| `Libraries/FudoWind` | 風：3D グリッドでの空気の動き |
| `Libraries/FudoWorld` | ホスト向けエントリポイント：モジュールの生成、ステップごとの進行、モジュール間の変更受け渡し |
| `Integrations/Unreal/Fudo` | Unreal Engine プラグイン |
| `tests` | コアのテスト（Catch2） |
| `docs` | ドキュメント：各機能の使い方と仕組み |

依存関係は一方向（下向き）のみです：`FudoWorld` は `FudoTerrain`、`FudoWater`、`FudoWind` を利用し、これらすべてが `FudoCore` を利用します。`FudoTerrain`、`FudoWater`、`FudoWind` は互いを意識しません。

## AI の利用について

Fudo の開発には、AI コーディングツールの [Claude Code](https://claude.com/claude-code) を利用しています。  
設計とその境界（レイヤー構成、各モジュールの担当範囲、モジュール間の結合方法）およびコーディング規約は作者が決定し、コードとドキュメントの大部分はその方針に沿って AI で作成しています。

現時点での、作者による各部分のレビュー状況は次のとおりです。

| 対象 | レビュー状況 |
|---|---|
| コア（`Libraries/`）、およびデバッグビューを除くプラグイン | レビュー済み |
| プラグインのデバッグビュー（`FudoDebug`） | おおまかにレビュー済み |
| テスト（`tests/`） | おおまかにレビュー済み。<br>コードを変更するたびに CI で実行しています（MSVC と Clang、サニタイザーを含む） |
| ビルド設定、CI、スクリプト | おおまかにレビュー済み |
| ドキュメント | レビュー済み。<br>日本語版は AI で翻訳し、作者が内容の確認と表現の調整を行っています |

プラグインへの変更は、作者が Unreal Engine でビルドし、動作を確認しています。

## ライセンス

[MIT](LICENSE) ライセンスのもとで公開されています。サードパーティ製ソフトウェアについては [THIRD_PARTY_LICENSE](THIRD_PARTY_LICENSE) を参照してください。
