# セットアップガイド

[English](GettingStarted.md) | 日本語

このページでは、サンプルプロジェクトを開くところから、自分のレベルに地形・水・風を配置するところまでを説明します。  
詳細は各ステップからそれぞれのトピックのページへリンクしています。

- [必要な環境](#必要な環境)
- [サンプルを試す](#サンプルを試す)
- [自分のプロジェクトに Fudo を追加する](#自分のプロジェクトに-fudo-を追加する)
- [設定とマテリアル](#設定とマテリアル)
- [レベルに地形・水・風を配置する](#レベルに地形水風を配置する)
- [次のステップ](#次のステップ)

## 必要な環境

- Windows（Win64）上の Unreal Engine 5.9：他のバージョンやプラットフォームはまだサポートされていません。
- C++ によるゲーム開発ワークロードをインストールした Visual Studio：プラグインは C++ のソースコードであるため、プロジェクトと一緒にビルドされます。

## サンプルを試す

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) は、Fudo の各機能を示すレベルを備えた Unreal Engine プロジェクトです。  
自分のプロジェクトに追加する前に Fudo の動作を確認する最も早い方法です。

1. FudoSampleUnreal をクローンします。アセットは Git LFS で管理されているため、Git LFS も必要です。
2. プロジェクト内で `python Tools/sync_deps.py` を実行します（Python 3.8 以降と git が必要）。これにより、Fudo プラグインが `Plugins/Fudo/` に配置されます。
3. `FudoSample.uproject` からプロジェクトファイルを生成してビルドし、プロジェクトを開きます。
4. デフォルトレベルの `L_FudoNiagara` でプレイを押します。

プレイ中は、WASD キーとマウスで飛び回れます。左クリックで地形の掘削または石の配置を行い、右クリックでその 2 つを切り替えます。  
F キーで見ている場所に水を追加します。サンプルの README にすべてのレベルと操作方法が記載されており、編集を試すには `L_FudoSandbox` が適しています。

## 自分のプロジェクトに Fudo を追加する

1. FudoEngine の [Releases](https://github.com/munimaru62o/FudoEngine/releases) ページから `Fudo-<バージョン>.zip` をダウンロードします。  
   GitHub がリリースごとに自動で付ける「Source code」はそのままプラグインとしては使えないので注意してください。
2. プロジェクトの `Plugins` フォルダに展開し、`Plugins/Fudo/Fudo.uplugin` となるように配置します。
3. プロジェクトファイルを生成してビルドします。`Plugins` に配置するとプラグインは有効になり、使用している Niagara も有効になります。

プラグインはソースコードであるため、プロジェクトは C++ プロジェクトである必要があります。  
ブループリントのみのプロジェクトは、C++ クラスを 1 つ追加する（Tools > New C++ Class）ことで C++ プロジェクトになります。

C++ から Fudo を使用するには、モジュールの `Build.cs` で依存関係に `FudoRuntime` を追加します。  
デバッグビュー（`FudoDebug`）は Shipping ビルドから除外されるため、Shipping 以外でのみ依存するようにします。

```csharp
PrivateDependencyModuleNames.Add("FudoRuntime");
if (Target.Configuration != UnrealTargetConfiguration.Shipping)
{
    PrivateDependencyModuleNames.Add("FudoDebug");
}
```

ブループリントではこれらの設定は不要です。Fudo のノードは `Fudo` カテゴリの下にあります。

リリースの代わりに FudoEngine の最新コミットを使用する場合は、サンプルのスクリプトを使います。  
FudoSampleUnreal から `Tools/sync_deps.py` と `fudo-deps.json` を自分のプロジェクトにコピーし、`python Tools/sync_deps.py` を実行してください。  
FudoEngine から `Plugins/Fudo/` にプラグインを組み立て、コミットを `fudo-deps.lock.json` に固定します。  
後で新しいコミットに更新するには、`python Tools/sync_deps.py --update` を実行してください。  
コマンドの詳細はサンプルの README を参照してください。

## 設定とマテリアル

Fudo はプロジェクト設定 > Plugins > Fudo で設定します。  
設定は `Config/DefaultFudo.ini` に保存されます。サンプルの値をベースとして使えるため、[サンプルのファイル](https://github.com/munimaru62o/FudoSampleUnreal/blob/main/Config/DefaultFudo.ini)をコピーするか、手動で設定してください。  
その中の `MaterialsTable` はサンプルのテーブルを指しているため、あとで自分のものに差し替えてください。

1. 空のマテリアル（Id 0、例：空気）と、少なくとも 1 つのソリッドなマテリアル（水を支え、風を遮るもの。例：`bIsSolid` をオンにした石）を含む `FFudoMaterialRow` の DataTable を作成します。  
   それを `MaterialsTable` に設定します。[マテリアル](terrain/Usage.ja.md#マテリアル) を参照してください。  
   サンプルのテーブル `DT_FudoMaterials` は、移行（コンテンツブラウザで右クリック > Asset Actions > Migrate）で持ってくることもできます。
2. 地形・水・風のセルサイズを設定します。  
   [地形](terrain/Usage.ja.md#設定)・[水](water/Usage.ja.md#設定)・[風](wind/Usage.ja.md#設定) の各設定を参照してください。

設定が有効な場合、Fudo はゲームワールドと共に起動します。  
無効な設定がある場合は、その理由がログに出力され、Fudo 全体、またはその設定が対象とする部分（例：風）が起動しません。

## レベルに地形・水・風を配置する

**地形：** 地形にしたいランドスケープやスタティックメッシュの上に `AFudoCaptureArea` を配置し、ソリッドなマテリアルを設定します。  
プレイ開始時に、ボックス内にあるものがセルに変換されます。メッシュにはシンプルコリジョンが必要です。  
[地形の使い方](terrain/Usage.ja.md) を参照してください。

**水：** `AFudoWaterArea` を配置し、水が存在しうる範囲にボックスを拡大縮小します。その後、エリア内のアクターに Fudo Water Source コンポーネントを追加すると、プレイ中にそのボックスから水が湧き出します。  
一度だけ水を追加する場合は、たとえばレベルブループリントから Fudo World Subsystem を取得し、そのサブシステムから水を取得します。次に、エリア内の座標と立方メートル単位の水量を指定して Enqueue Add を呼び出します。  
[水の使い方](water/Usage.ja.md) を参照してください。

**風：** 風を発生させたい空間に、注目したい範囲より少し大きめに `AFudoWindArea` を配置し、`AmbientWind` を設定します。  
[風の使い方](wind/Usage.ja.md) を参照してください。

**確認：** プレイを押し、コンソールからデバッグビューをオンにします。  
`Fudo.Debug.ShowTerrain 1`、`Fudo.Debug.ShowWater 1`、`Fudo.Debug.ShowWind 1`。[デバッグビュー](debug/Usage.ja.md) を参照してください。

Fudo 自身はゲーム用に何も描画しません。ワールドの状態を計算し、それをゲーム側が描画します。  
水は独自のマテリアルで描画でき、水と風は Niagara パーティクルにも渡せます。  
[水の描画](water/Usage.ja.md#水の描画) および [Niagara での水と風の使い方](niagara/Usage.ja.md) を参照してください。

## 次のステップ

| トピック | 使い方 | 仕組み |
|---|---|---|
| 全体 | | [Fudo の仕組み](HowItWorks.ja.md) |
| グリッド | | [グリッドの仕組み](grid/HowItWorks.ja.md) |
| 地形 | [地形の使い方](terrain/Usage.ja.md) | [地形の仕組み](terrain/HowItWorks.ja.md) |
| 水 | [水の使い方](water/Usage.ja.md) | [水の仕組み](water/HowItWorks.ja.md) |
| 風 | [風の使い方](wind/Usage.ja.md) | [風の仕組み](wind/HowItWorks.ja.md) |
| 描画 | [マテリアルを使った水の描画](water/Usage.ja.md#水の描画)<br>[Niagara での水と風の使い方](niagara/Usage.ja.md) | [水の描画の仕組み](drawing/HowItWorks.ja.md) |
| デバッグビュー | [デバッグビュー](debug/Usage.ja.md) | |
| プロファイリング | [処理時間の計測](profiling/Usage.ja.md) | |
