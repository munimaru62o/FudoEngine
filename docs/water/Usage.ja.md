# 水の使用方法

[English](Usage.md) | 日本語

このページでは、Unreal Engine で Fudo の水を使用する方法を説明します。  
レベルに配置するもの、各種設定、水の状態の取得・変更・描画、そして水に物体を浮かべる方法を扱います。

水の計算方法については、[水の仕組み](HowItWorks.ja.md) を参照してください。

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*プールのダムが開き、水の流れによって浮かんでいた箱や丸太が外へ運ばれていきます。プール、壁、岩には通常のメッシュを使用しています。*

- [できること](#できること)
- [クイックスタート](#クイックスタート)
- [設定](#設定)
- [水の取得と変更](#水の取得と変更)
- [水の描画](#水の描画)
- [物体を浮かべる](#物体を浮かべる)
- [パーティクル（Niagara）](#パーティクルniagara)
- [単位と座標軸](#単位と座標軸)
- [サンプルマップ](#サンプルマップ)
- [制限事項とトラブルシューティング](#制限事項とトラブルシューティング)
- [開発中の機能](#開発中の機能)

## できること

- レベルの地面に沿って水が流れ、くぼみに溜まり、水位が均されていきます。
- 地面の形状はレベルから取得されます。Landscape や Static Mesh のコリジョンを Fudo の地形に変換します。
- 実行中に地形を掘ったり盛り上げたりすると、水の流れも変化します。掘った穴には水が流れ込み、設置した壁によって水の流れをせき止めることができます。
- 任意の位置における水の状態（水位、水深、速度）を C++ と Blueprint から取得できます。
- 水の情報をテクスチャとしてマテリアルに渡し、ゲームに合わせた方法で描画できます。
- 物理オブジェクトを水に浮かべ、水の流れに沿って移動させるコンポーネントを利用できます。

## クイックスタート

```mermaid
flowchart LR
    subgraph Level["レベル"]
        WaterArea["AFudoWaterArea<br/>水が存在する範囲"]
        Capture["AFudoCaptureArea<br/>地形に変換するレベルの範囲"]
        Surface["水面用の Actor<br/>+ UFudoWaterParametersComponent"]
        Body["物理 Actor<br/>+ UFudoBuoyancyComponent"]
    end
    Subsystem["UFudoWorldSubsystem<br/>（ゲームワールドとともに生成）"]
    WaterArea --> Subsystem
    Capture --> Subsystem
    Subsystem --> Water["UFudoWater"]
    Water --> Surface
    Water --> Body
```

| 手順 | 作業内容 |
|---|---|
| 1. 設定 | Project Settings > Plugins > Fudo で Fudo の設定を行います（[設定](#設定) を参照）。少なくとも空のマテリアル（Id 0）と1つの固体マテリアルを含む、マテリアル用 DataTable も設定してください。 |
| 2. 水の領域 | `AFudoWaterArea` を配置し、ボックスを水が存在し得る範囲に合わせてスケールします。ボックスの底面が最も低い地面の高さになります。 |
| 3. 地形 | 水が流れる Landscape やメッシュを覆うように、1つ以上の `AFudoCaptureArea` を配置し、固体マテリアルを割り当てます。プレイ開始時のキャプチャを省略するには、`AFudoBakedTerrain` を追加し、詳細パネルから Bake を実行します。 |
| 4. 水の追加 | C++ または Blueprint から `UFudoWater::EnqueueAdd` を使って水を追加します（[水の取得と変更](#水の取得と変更) を参照）。 |
| 5. 水の確認 | デバッグ表示を有効にします（コンソールで `Fudo.Debug.ShowWater 1` を実行すると水深に応じて着色された水が表示され、浮遊物を支えられないほど浅い場所はオレンジ色になります。`Fudo.Debug.ShowWaterFlow 1` では流れを示す矢印が表示されます。[デバッグ表示](../debug/Usage.ja.md) を参照）。または、独自のマテリアルで描画します（[水の描画](#水の描画) を参照）。 |
| 6. 物体を浮かべる | ルートコンポーネントが物理シミュレーションを行う Actor に `UFudoBuoyancyComponent` を追加します（[物体を浮かべる](#物体を浮かべる) を参照）。 |

浮遊する物体は、Fudo の地形ではなく Chaos を通じてレベルと衝突します。  
そのため、レベル側の実際のコリジョンを残しておいてください。例えば、プールには Fudo の地形だけでなく、コリジョンを持つ壁も必要です。

## 設定

設定は Project Settings > Plugins > Fudo から行います。まずはサンプルプロジェクトの値を参考にしてください。

| 設定 | サンプル値 | 意味 |
|---|---|---|
| `WaterCellSize` | 0.5 m | カラム（上から見た格子の1マス分の水）1つの幅です。2のべき乗で、`TerrainCellSize` 以上の値を指定します。地形と同じサイズにするのが最適です。カラムが大きいと、カラムの幅より狭い溝には水が流れない場合があります。 |
| `WaterChunkShift` | 4 | チャンクの X・Y 方向のカラム数を決めます。カラム数は各方向とも 2^shift です（4 の場合は 16 × 16）。水の領域はチャンク単位で構成されます。 |
| `WaterPipeDepth` | 1.0 m | 水の一般的な深さです。波はおよそ √(gravity × depth) の速度で伝わります。水深が 1 m の場合、約 3 m/s です。値を大きくすると、1秒あたりのステップ数を増やすか、カラムを大きくする必要があります。 |
| `WaterFlowDamping` | 0.5 /s | 水の流れがどのくらいの速さで落ち着くかを決めます。0 の場合、波は収まりません。 |
| `StepsPerSecond` | 30 | ゲーム時間1秒あたりに実行する固定ステップ数です。 |
| `MaxStepsPerFrame` | 4 | 1フレームで実行するステップ数の上限です。フレームの処理が遅くなった場合、次のフレームまでさらに遅くなることを避けるため、ワールドの進行速度を遅くします。 |
| `TerrainCellSize`、`TerrainChunkShift`、`TerrainMaxTrackedChunks` | 0.5 m、4、1024 | 地形の格子に関する設定です。 |
| `MaterialsTable` | `DT_FudoMaterials` | `FFudoMaterialRow` の行を持つ DataTable です。固体として設定されたマテリアルに沿って水が流れます。 |

例えば、ステップ時間が長すぎて水の計算が安定しないなど、設定値が無効な場合はワールドが生成されず、エラーがログに出力されます。  
重力にはレベルの重力設定（World Settings または Project Settings > Physics）が使用されます。Chaos でも同じ値が使用されます。

`AFudoWaterArea`：

| 部分 | 意味 |
|---|---|
| 上から見たボックス | ボックスが接触するすべての水チャンクが計算領域になります。そのため、実際の領域はボックスの外側にも最大1チャンク分広がる場合があります。水はこの領域の外へ流れません。 |
| ボックスの底面 | 地形に固体部分が存在しない場所の地面になります。この高さより下にある地形は、水からは認識されません。 |
| ボックスの上面 | 使用されません。 |

水が存在するかどうかにかかわらず、計算領域内のすべてのカラムが各ステップで計算されます。そのため、領域は必要な大きさにとどめてください。

## 水の取得と変更

Subsystem から水を取得します。レベルに `AFudoWaterArea` が存在しない場合、取得結果は null になります。

```cpp
UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater();
if (water != nullptr && water->IsInArea(location))
{
    water->EnqueueAdd(location, 2.0f);   // 2立方メートルの水を次のステップで追加
}
```

| `UFudoWater` の関数 | 用途 |
|---|---|
| `EnqueueAdd(Location, CubicMeters)` | 指定した位置に、次のステップで水を追加します。水はその場所の地面の上に追加されます。 |
| `AddSource(Owner, Box, CubicMetersPerSecond)`、`RemoveSource(SourceId)` | ボックス内のカラムに水を分配し、毎ステップ水を追加する水源（例えば湧き水）を設置・削除します。 |
| `AddDrain(Owner, Box)`、`RemoveDrain(DrainId)` | ボックス内のカラムにある水を毎ステップすべて取り除く排水口（例えば川の下流）を設置・削除します。 |
| `IsInArea(Location)` | 指定した位置に水が存在し得るかどうかを返します。上から見て計算領域内にあるかを判定します。 |
| `GetDepth(Location)` | 指定した位置の水深（cm）を返します。 |
| `IsUnderwater(Location)` | 指定した位置が地面と水面の間にあるかどうかを返します。 |
| `FindSurface(Location, OutSurface)` | 周囲のカラムから滑らかに補間した、指定位置の水位・水深・速度を取得します。計算領域の外では false を返します。 |
| `GetSurfaceTexture()`、`GetSurfaceBounds()` | 水のテクスチャと、そのテクスチャが覆う領域を取得します（[水の描画](#水の描画) を参照）。 |

これらの関数はすべて Blueprint ノードとしても利用できます（カテゴリ：Fudo | Water）。

地形の編集には `UFudoTerrain` を使用します（`UFudoWorldSubsystem::GetTerrain` から取得）。  
セルのマテリアル設定、ボックス領域の塗りつぶし、線に沿ったセルの選択などを行えます。

これらの関数はいつ呼び出しても安全です。ゲームワールドが終了した後に呼び出された場合は何も行わず、失敗時に定義された戻り値を返します。  
ただし、水面のテクスチャは例外です。一度作成されると最後の水の状態のまま保持され、`GetSurfaceTexture`と`GetSurfaceBounds`はそのテクスチャと範囲を返し続けます。

### 水源と排水口

水源と排水口は削除されるまで有効であり、フレームレートにかかわらず、一定の割合で水を追加または除去し続けます。  
それぞれに**所有者（Owner）**を設定します。所有者が破棄されると、水源または排水口も自動的に削除されます。  
そのため、Actor が `BeginPlay` で設置し、その後の管理を行わなくても構いません。

```cpp
void AMySpring::BeginPlay()
{
    Super::BeginPlay();
    if (UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater(); water != nullptr)
    {
        // このActorのバウンディングボックス内に、毎秒0.5立方メートルの水を追加する水源を設置する。
        // このActorが破棄されるまで有効。
        water->AddSource(this, GetComponentsBoundingBox(), 0.5f);
    }
}
```

- ボックスに含まれるカラムは、上から見て中心点がボックス内にあるカラムです。ボックスの高さは使用されません。
  すべてのカラムが計算領域内にあり、かつ少なくとも1つのカラムがボックス内に含まれている必要があります。
- 排水口と水源が重なっている場合は、排水口が優先されます。
- 早めに削除する場合は、`AddSource` または `AddDrain` の戻り値として得られる ID を保持し、`RemoveSource` または `RemoveDrain` を呼び出してください。
  所有者が破棄されたことは、次にワールドの進行処理が実行されたフレームの後に検出されます。そのため、水源または排水口は最大でもう1フレームだけ動作します。

## 水の描画

Fudo は水の情報を提供し、ゲーム側がその見た目を決定します。

```mermaid
flowchart LR
    Water["UFudoWater<br/>水面テクスチャ"] --> Component["UFudoWaterParametersComponent<br/>自分の Actor に追加"]
    Component -- "FudoWaterSurface<br/>FudoWaterBounds<br/>FudoWaterFullyWetDepth" --> Material["自分のマテリアル<br/>（FudoWater.ush を使う Custom ノード）"]
    Material --> Mesh["自分のメッシュ<br/>水位に合わせて移動"]
```

1. 水の計算領域を覆うメッシュを持つ Actor を作成します。例えば、各カラムに1つずつ頂点を配置したグリッドを用意します。
2. マテリアルに次のパラメータを設定します。
   - `FudoWaterSurface`（Texture Object）
   - `FudoWaterBounds`（Vector）
   - `FudoWaterFullyWetDepth`（Scalar）
3. マテリアル内の Custom ノードで、`/Plugin/Fudo/FudoWater.ush` の関数を使って水の情報を読み取ります。例えば、頂点を水位に合わせて移動させたり（World Position Offset）、水が存在しない場所でメッシュを非表示にしたりできます。
   カラムの中心ではなく、任意の位置にある水面の情報を取得する場合は、`FudoWaterSampleOnSurface` を使用してください。
   この関数は、周囲のカラムのいずれかが十分に濡れている間は、乾燥したカラムの地面の高さを水位の計算から除外します。そのため、水位が水際に向かって不自然に上昇することはありません。
   周囲のカラムがすべて浅くなると、乾燥に合わせて地面の高さを滑らかに補間へ戻します。そのため、最後のカラムが乾燥したときにも水位が急変しません。
4. Actor に `UFudoWaterParametersComponent` を追加します。プレイ開始時に、`FudoWaterSurface` を持つすべてのマテリアルスロットへパラメータを設定します。
   Actor 自身の `BeginPlay` でメッシュを生成する場合は、その後に `UpdateMaterials()` を呼び出してください。

| テクスチャチャンネル | 値 |
|---|---|
| R | 水位（cm）。水が存在しない場所では地面の高さになります。 |
| G | 水深（cm） |
| B、A | X方向およびY方向の速度（cm/s） |

サンプルプロジェクトにある `AFudoSampleWaterSurface` と `M_FudoSampleWater` が、実装全体の例になっています。

## 物体を浮かべる

ルートコンポーネントが物理シミュレーションを行う Actor に `UFudoBuoyancyComponent` を追加します。  
例えば、Simulate Physics を有効にした Static Mesh Actor が該当します。

| プロパティ | デフォルト値 | 意味 |
|---|---|---|
| `Buoyancy` | 2 | ボックス全体が水中にあるときに、水が物体の重量の何倍の浮力を与えるかを決めます。1未満では沈み、1では水面のすぐ下に浮かび、2では半分が水中に沈んだ状態で浮かびます。 |
| `WaterDrag` | 1 /s | 物体が水の速度にどのくらいの速さで追従するかを決めます。値を大きくすると、水の流れに早く乗り、上下の揺れも早く収まります。フレームレートより十分に小さい値にしてください（例えば 10 未満）。 |
| `PointCounts` | 2 × 2 × 2 | メッシュを囲むボックスの X・Y・Z 各方向に配置するサンプル点の数です（各方向 1～8）。点を増やすと水の動きをより細かく反映できますが、その分処理コストも増加します。 |

| 目的 | 変更する設定 |
|---|---|
| 浮かぶ位置を低くする／高くする | `Buoyancy` を小さくする／大きくする |
| 水の流れに早く追従させ、早く落ち着かせる | `WaterDrag` を大きくする |
| 波に合わせて、より滑らかに傾くようにする | `PointCounts` を大きくする |

丸太やボールのような球形の物体は、ボックスの角も物体の一部として扱われるため、実際の形状から想定される位置よりも少し高く浮くことがあります。  
浮力と抗力は質量に比例するため、質量を変更しても物体の浮き方は変わりません。  
Niagara などのパーティクルは、このコンポーネントでは扱いません。[パーティクル（Niagara）](#パーティクルniagara) を参照してください。



## パーティクル（Niagara）

### セットアップ

1. **GPU Emitterを使用してください。** データインターフェースがテクスチャを読み取れるのは、GPUシミュレーションの場合のみです。

   また、以下のUV座標はワールド空間の位置を基準とするため、Local Spaceは無効にしておいてください（デフォルトでは無効です）。

2. Niagaraコンポーネントを持つActorに、`UFudoNiagaraParametersComponent`（モジュール：`FudoNiagara`）を追加します。

3. 以下のユーザーパラメータをNiagara Systemに追加します。ゲーム開始時に、このコンポーネントが `FudoWaterSurface` を持つ各Systemに対してパラメータを設定します。

   その後、ActorにNiagaraコンポーネントを追加したり、使用するSystemを変更したりした場合は、`UpdateNiagaraComponents()` を呼び出してください。

| ユーザーパラメータ | 型 | 値 |
|---|---|---|
| `FudoWaterSurface` | Texture | 水面テクスチャ（各チャンネルの詳細は[水の描画](#水の描画)を参照） |
| `FudoWaterBoundsMin` | Position | XとYが最小となる領域の角の座標（cm）。Zは0 |
| `FudoWaterBoundsSize` | Vector 2D | X軸・Y軸方向の領域のサイズ（cm） |
| `FudoWaterFullyWetDepth` | Float | 岸辺付近で、あるカラムを十分に濡れていると判定するための深さ（cm） |

このコンポーネントは、`FudoWindVelocity` を持つSystemに対して風の情報も設定します（風の[パーティクル（Niagara）](../wind/Usage.ja.md#パーティクルniagara)を参照）。

### 水面情報の読み取り

Texture Sampleデータインターフェースを使用し、以下のUV座標で `FudoWaterSurface` をサンプリングします。

```text
(Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize
```

水面情報を取得するだけであれば、これだけで十分です。  
水面より下にあるパーティクルを押し上げたり、水の速度に合わせてパーティクルを移動させたりするエフェクトに利用できます。

### 水面に浮かべる

通常の1回のサンプリングでは、パーティクル周辺のカラムの情報をブレンドします。  
しかし、岸辺付近では乾いた（水のない）カラムの地面もブレンド対象に含まれるため、その高さに配置したパーティクルが岸辺に沿って上昇してしまいます。

水面上にパーティクルを留めるには、パーティクル周辺の4つのカラムを読み取り、`FudoWaterBlendOnSurface` を使ってブレンドしてください。

この関数は、周囲に十分に濡れたカラム（水深が `FudoWaterFullyWetDepth` 以上）が存在する間は、乾いたカラムの地面を水面の高さに含めません。  
そして、周囲のカラムが浅くなり、乾いていくにつれて、徐々に地面の高さをブレンドに戻します。

Custom HLSLノードで、Virtual Include File Pathsに `/Plugin/Fudo/FudoWaterColumns.ush` を追加してください。

```hlsl
// Inputs: Surface (Texture Sample data interface), BoundsMin, BoundsSize, Location, FullyWetDepth. Output: Water (Vector 4)
float2 columnCounts;
Surface.GetTextureDimensions(0, columnCounts);
const FFudoWaterColumnsAround around = FudoWaterGetColumnsAround((Location.xy - BoundsMin.xy) / BoundsSize, columnCounts);
float4 first, next, above, diagonal;
Surface.SampleTexture2D(around.FirstUV, 0, first);
Surface.SampleTexture2D(around.FirstUV + float2(around.Texel.x, 0), 0, next);
Surface.SampleTexture2D(around.FirstUV + float2(0, around.Texel.y), 0, above);
Surface.SampleTexture2D(around.FirstUV + around.Texel, 0, diagonal);
const FFudoWaterColumn column = FudoWaterBlendOnSurface(first, next, above, diagonal, around.Fraction, FullyWetDepth);
Water = float4(column.Level, column.Depth, column.Velocity);
```

### 注意点・よくある問題

| 症状 | 原因 | 対処方法 |
|---|---|---|
| パーティクルが水面情報を取得できない | エミッターがCPUで実行されている。データインターフェースはCPU上ではテクスチャを読み取れない | GPU Emitterを使用してください。 |
| 別の場所の水面情報を取得してしまう | Local Spaceが有効になっており、位置がワールド空間の座標になっていない | Local Spaceを無効にするか、位置をあらかじめワールド空間に変換してください。 |
| 水面に浮かべたパーティクルが岸辺に沿って上昇してしまう | 1回のサンプリングでは、乾いたカラムの地面の高さもブレンドされてしまう | `FudoWaterBlendOnSurface` を使用して、4つのカラムをブレンドしてください（[水面に浮かべる](#水面に浮かべる)を参照）。 |
| Custom HLSLノードのコンパイルに失敗する | `FudoWater.ush` をインクルードしている。このファイルにはテクスチャを読み取る関数が含まれており、NiagaraはCPU向けにもノードをコンパイルするため | 代わりに `FudoWaterColumns.ush` をインクルードしてください。 |
| ゲーム上ではパーティクルがほとんど動かないが、Niagaraエディタ上では正常に見える | `Solve Forces and Velocity` の後にSystemが `Particles.Velocity` または `Particles.Position` を設定している。最適化されたビルドでは、ソルバーが書き込んだ値が保持されないため | これらの値はソルバーより前に設定してください。また、Niagaraエディタ上で最適化されたビルドの挙動を確認するには、Performanceモードを有効にしてください。 |



## 単位と座標軸

| | Unreal Engine（このページおよびプラグイン） | Fudo コア |
|---|---|---|
| 長さ | cm | m |
| 速度 | cm/s | m/s |
| 追加する水の体積 | m³（`CubicMeters`） | m³ |
| 座標軸 | Z が上、X が前、Y が右 | 同じ |

Project Settings の設定値はコアと同じメートル単位です。設定名または単位表記から、そのことが分かるようになっています。

## サンプルマップ

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) プロジェクトには、次のサンプルマップがあります。

| マップ | 内容 |
|---|---|
| `L_FudoWater` | Fudo の地形で作られたプールとダムです。数秒後にダムが開き、水が斜面に沿って流れます。 |
| `L_FudoCapture` | 通常のレベルを地形としてキャプチャし、その地形に沿って水を流す例です。地形はエディタでベイクされています。 |
| `L_FudoBuoyancy` | プールに浮かぶ丸太や箱が、ダムを通って流されていく例です。プール、壁、岩にはコリジョンを持つメッシュを使用しています。 |
| `L_FudoNiagara` | 水源から水が供給され、岩の間を曲がりくねって流れ、排水口へ到達する川です。Niagara の葉が水面に浮かんで流れていきます。 |

プレイ中は、左クリックで地形を掘り、右クリックでマテリアルを配置できます。また、F キーを押すとカメラが向いている場所に水を追加できます。

## 制限事項とトラブルシューティング

| 症状 | 原因 | 対処方法 |
|---|---|---|
| 水がまったく存在しない（`GetWater` が null） | レベルに `AFudoWaterArea` が存在しない、または設定値が無効です。 | Water Area を配置してください。設定エラーについてはログを確認してください。 |
| 指定した位置に水を追加しても表示されない | 位置が計算領域の外にある、または追加する水量が 0 以下です。 | `EnqueueAdd` は false を返し、理由をログに出力します。`IsInArea` で位置を確認してください。 |
| 水源または排水口を設置できない | ボックスが計算領域の外にはみ出している、またはカラムの幅より狭くなっています。 | `AddSource` と `AddDrain` は 0 を返し、理由をログに出力します。ボックスを計算領域内に収め、少なくとも1カラム分以上の幅を確保してください。 |
| レベルが存在しないかのように水が通り抜ける | レベルが Fudo の地形にキャプチャされていません。 | 固体マテリアルを指定した `AFudoCaptureArea` で対象を覆ってください。メッシュには単純なコリジョンが必要です。また、Movable ではなく、WorldDynamic をブロックする設定にしてください。 |
| 薄い壁を水が通り抜ける | 壁がカラムより薄く、地形へのキャプチャ時に検出されませんでした。 | キャプチャされた壁は、その壁が占めるすべてのセルを埋めます。壁に単純なコリジョンが設定されていることと、キャプチャ領域内にあることを確認してください。 |
| 見えない壁で水が止まる | 水が計算領域の境界に到達しています。 | 計算領域を広げてください。 |
| 橋の下やトンネル内に水が存在しない | 1つのカラムに存在できる地面は1つだけであり、水は最も高い固体セルの上に存在します。 | 現時点ではサポートされていません。 |
| 浮遊する物体が床をすり抜ける | 床が Fudo の地形としてしか存在していません。 | レベル側に実際のコリジョンを設定してください。Fudo の地形は物理コライダーではありません。 |
| 変更したメッシュが反映されない | 地形がベイク済みであるか、プレイ開始時にキャプチャされた状態です。 | 再度ベイクする（`AFudoBakedTerrain`）か、実行中に `UFudoTerrain` を使って地形を編集してください。 |
| ワールドの進行が実時間より遅くなる | 1フレームの処理時間が、`MaxStepsPerFrame` で許可されるステップ数を超えています。 | 計算領域を小さくする、カラムを大きくする、または `StepsPerSecond` を小さくしてください。 |

## 開発中の機能

- **波紋（Ripples）**：物体が水面に触れた位置を検出し、その場所に波紋を描画する機能。
