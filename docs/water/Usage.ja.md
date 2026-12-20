# 水の使い方

[English](Usage.md) | 日本語

このページでは、Unreal Engine で Fudo の水を使う方法を説明します。レベルに置くもの、設定、水の読み方と描き方、水に物を浮かせる方法です。
水の計算の仕組みは、[水の仕組み](HowItWorks.ja.md)を読んでください。

https://github.com/user-attachments/assets/6ddfa27e-2777-43ac-b846-c21a727c4304

*プールのダムが開き、水が、浮いている箱と丸太を一緒に運び出します。プール、壁、岩は、ふつうのメッシュです。*

- [できること](#できること)
- [すぐに試す](#すぐに試す)
- [設定](#設定)
- [水を読み書きする](#水を読み書きする)
- [水を描く](#水を描く)
- [物を浮かせる](#物を浮かせる)
- [Niagara の粒子](#niagara-の粒子)
- [単位と軸](#単位と軸)
- [サンプルのマップ](#サンプルのマップ)
- [制限とトラブルシューティング](#制限とトラブルシューティング)
- [作業中のもの](#作業中のもの)

## できること

- レベルの地面の上を流れ、くぼみに溜まり、水位が均される水。
- 地面は、レベルそのものから作ります。ランドスケープとスタティックメッシュのコリジョンを、Fudo の地形に取り込みます。
- ゲーム中に地形を掘ったり盛ったりすると、水の流れる先が変わります。掘った穴に流れ込み、盛った壁で止まります。
- 任意の位置の水（水位、深さ、速さ）を、C++ と Blueprint から読めます。
- 水をマテリアル用のテクスチャとして渡すので、ゲームの好きな見た目で描けます。
- 物理の体を浮かせて、流れに乗せるコンポーネント。

## すぐに試す

```mermaid
flowchart LR
    subgraph Level["レベル"]
        WaterArea["AFudoWaterArea<br/>水がある範囲"]
        Capture["AFudoCaptureArea<br/>レベルのどこを<br/>地形にするか"]
        Surface["あなたの水面の Actor<br/>+ UFudoWaterParametersComponent"]
        Body["物理の Actor<br/>+ UFudoBuoyancyComponent"]
    end
    Subsystem["UFudoWorldSubsystem<br/>（ゲームのワールドと一緒に作られる）"]
    WaterArea --> Subsystem
    Capture --> Subsystem
    Subsystem --> Water["UFudoWater"]
    Water --> Surface
    Water --> Body
```

| 手順 | すること |
|---|---|
| 1. 設定 | Project Settings > Plugins > Fudo で Fudo の設定をします（[設定](#設定)を参照）。物質の DataTable には、少なくとも空の物質（Id 0）と、固体の物質を1つ入れます。 |
| 2. 水の範囲 | `AFudoWaterArea` を置き、その箱を水がありうる場所に合わせて大きくします。箱の底が、いちばん低い地面です。 |
| 3. 地形 | 水を流したいランドスケープとメッシュの上に `AFudoCaptureArea` を1つ以上置き、固体の物質を設定します。Play の開始時の取り込みを省くには、`AFudoBakedTerrain` を足して、その Details で Bake を押します。 |
| 4. 水 | C++ か Blueprint から、`UFudoWater::EnqueueAdd` で水を足します（[水を読み書きする](#水を読み書きする)を参照）。 |
| 5. 見る | デバッグ表示をオンにします（コンソールで、深さで色分けした水には `Fudo.Debug.ShowWater 1`、オレンジは浮くものには薄すぎるところです。流れの矢印には `Fudo.Debug.ShowWaterFlow 1`。[デバッグ表示](../debug/Usage.ja.md)を参照）。または、自分のマテリアルで描きます（[水を描く](#水を描く)を参照）。 |
| 6. 物を浮かせる | ルートが物理シミュレーションをする Actor に、`UFudoBuoyancyComponent` を足します（[物を浮かせる](#物を浮かせる)を参照）。 |

浮いている体は、Fudo の地形ではなく、Chaos でレベルと衝突します。そのため、レベルの本物のコリジョンは残しておいてください（たとえば、プールには Fudo の地形だけでなく、コリジョンのある壁が要ります）。

## 設定

Project Settings > Plugins > Fudo。サンプルのプロジェクトの値から始めるのがおすすめです。

| 設定 | サンプル | 意味 |
|---|---|---|
| `WaterCellSize` | 0.5 m | 1つの列の辺の長さ。2 の累乗で、`TerrainCellSize` より小さくしない。地形と同じがいちばんよい。列が大きいと、列より狭い溝に水が流れないことがある。 |
| `WaterChunkShift` | 4 | 1つのチャンクは、X と Y に 2^shift 列（4 → 16 × 16）。範囲はチャンク単位で作られる。 |
| `WaterPipeDepth` | 1.0 m | 水のおおよその深さ。波は約 √(重力 × 深さ) で進み、1 m なら約 3 m/s。大きくするなら、1秒あたりのステップを増やすか、列を大きくする必要がある。 |
| `WaterFlowDamping` | 0.5 /s | 水が落ち着く速さ。0 だと、波がいつまでも収まらない。 |
| `StepsPerSecond` | 30 | ゲームの時間の1秒あたりの、決まったステップの数。 |
| `MaxStepsPerFrame` | 4 | 1つのフレームで進めるステップの最大数。フレームが遅いときは、次のフレームをさらに遅くする代わりに、ワールドがゆっくり進む。 |
| `TerrainCellSize`、`TerrainChunkShift`、`TerrainMaxTrackedChunks` | 0.5 m、4、1024 | 地形の格子。 |
| `MaterialsTable` | `DT_FudoMaterials` | `FFudoMaterialRow` の行。水は、固体とした物質に沿って流れる。 |

設定が正しくない場合（たとえば、水が安定しないほどステップが長い）、ワールドは作られず、エラーがログに出ます。
重力は、レベルの重力（World Settings、または Project Settings > Physics）で、Chaos と同じものです。

`AFudoWaterArea`：

| 部分 | 意味 |
|---|---|
| 上から見た箱 | 範囲は、箱が触れるすべての水のチャンク。そのため、箱から最大でチャンク1つ分はみ出すことがある。水は範囲の外に流れ出ない。 |
| 箱の底 | 上に固体がないところの地面。これより下の地形は、水からは見えない。 |
| 箱の上面 | 使わない。 |

範囲のすべての列は、水があってもなくても、ステップごとに計算します。範囲は必要な大きさだけにしてください。

## 水を読み書きする

水は Subsystem から取ります。レベルに `AFudoWaterArea` がなければ null です。

```cpp
UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater();
if (water != nullptr && water->IsInArea(location))
{
    water->EnqueueAdd(location, 2.0f);   // 2 cubic meters, applied at the next step
}
```

| `UFudoWater` の関数 | 使い道 |
|---|---|
| `EnqueueAdd(Location, CubicMeters)` | 次のステップで、ある位置に水を足す。その位置の地面の上に乗る。 |
| `AddSource(Owner, Box, CubicMetersPerSecond)`、`RemoveSource(SourceId)` | 箱の中の列に分けて、ステップごとに水を足す湧き出し（たとえば泉）を置く、取り除く。 |
| `AddDrain(Owner, Box)`、`RemoveDrain(DrainId)` | 箱の中の列の水を、ステップごとにすべて取り除く排水（たとえば川の下流の端）を置く、取り除く。 |
| `IsInArea(Location)` | ある位置に水がありうるか（上から見て範囲の中か）。 |
| `GetDepth(Location)` | ある位置の深さ（cm）。 |
| `IsUnderwater(Location)` | ある位置が、地面と水位のあいだにあるか。 |
| `FindSurface(Location, OutSurface)` | ある位置の水位、深さ、速さ。周りの列からなめらかに混ぜる。範囲の外では false。 |
| `GetSurfaceTexture()`、`GetSurfaceBounds()` | 水のテクスチャと、それが覆う範囲（[水を描く](#水を描く)を参照）。 |

どれも Blueprint のノードにもなっています（カテゴリ Fudo | Water）。地形は `UFudoTerrain`（`UFudoWorldSubsystem::GetTerrain` から）で編集します。セルの物質の設定、箱の範囲を埋める、線に沿ってセルを選ぶ、などです。

関数は、いつ呼んでも安全です。ゲームのワールドが終わった後は、何もせず、失敗のときの値を返します。

### 湧き出しと排水

湧き出しと排水は、取り除くまで続きます。そのため、フレームレートによらず、同じ割合で水が入り続け、出続けます。
それぞれに**持ち主**があり、持ち主が破棄されると、自動で取り除かれます。Actor は `BeginPlay` で置いておけば、後は気にしなくて済みます。

```cpp
void AMySpring::BeginPlay()
{
    Super::BeginPlay();
    if (UFudoWater* water = GetWorld()->GetSubsystem<UFudoWorldSubsystem>()->GetWater(); water != nullptr)
    {
        // A spring of half a cubic meter per second over the box of this actor, until this actor is destroyed
        water->AddSource(this, GetComponentsBoundingBox(), 0.5f);
    }
}
```

- 箱の列は、上から見て、中心が箱の中にある列です。箱の高さは使いません。
  すべての列が範囲の中にあり、少なくとも1つの列が箱の中にある必要があります。
- 排水が湧き出しと重なるところでは、排水が勝ちます。
- 早めに取り除くには、`AddSource` や `AddDrain` が返す Id を持っておき、`RemoveSource` や `RemoveDrain` を呼びます。
  持ち主の破棄には、ワールドを進めた次のフレームの後に気づくので、その湧き出しや排水は、最大で1フレーム長く働きます。

## 水を描く

Fudo は水を渡し、見た目はゲームが決めます。

```mermaid
flowchart LR
    Water["UFudoWater<br/>水面のテクスチャ"] --> Component["UFudoWaterParametersComponent<br/>あなたの Actor に付ける"]
    Component -- "FudoWaterSurface<br/>FudoWaterBounds<br/>FudoWaterFullyWetDepth" --> Material["あなたのマテリアル<br/>（FudoWater.ush を使う Custom ノード）"]
    Material --> Mesh["あなたのメッシュ<br/>水位まで持ち上げる"]
```

1. 水の範囲の上にメッシュを持つ Actor を作ります。たとえば、列ごとに頂点が1つある格子です。
2. パラメータ `FudoWaterSurface`（Texture Object）、`FudoWaterBounds`（Vector）、`FudoWaterFullyWetDepth`（Scalar）を持つマテリアルを設定します。
3. マテリアルの Custom ノードで、`/Plugin/Fudo/FudoWater.ush` の関数を使って水を読みます。たとえば、頂点を水位まで動かし（World Position Offset）、乾いたところではメッシュを隠します。
   列の中心ではない任意の位置で、水の上にあるものには、`FudoWaterSampleOnSurface` を使います。
   その水位は、周りに十分に濡れた列があるあいだは、乾いた列の地面を混ぜないので、岸に向かって上がりません。
   周りの列がみな浅いところでは、乾くにつれて地面を混ぜ戻すので、最後の列が乾いたときに水位がとびません。
4. Actor に `UFudoWaterParametersComponent` を足します。Play の開始時に、`FudoWaterSurface` を持つすべてのマテリアルのスロットに、パラメータを渡します。
   Actor が自分の `BeginPlay` でメッシュを作るなら、その後で `UpdateMaterials()` を呼びます。

| テクスチャのチャンネル | 値 |
|---|---|
| R | 水位（cm）。乾いているところは、地面の高さ。 |
| G | 深さ（cm） |
| B、A | X と Y の向きの速さ（cm/s） |

サンプルのプロジェクトの `AFudoSampleWaterSurface` と `M_FudoSampleWater` が、ひととおりそろった例です。

## 物を浮かせる

ルートのコンポーネントが物理シミュレーションをする Actor（たとえば、Simulate Physics をオンにした Static Mesh Actor）に、`UFudoBuoyancyComponent` を足します。

| プロパティ | 初期値 | 意味 |
|---|---|---|
| `Buoyancy` | 2 | 箱全体が水に沈んだとき、水が重さの何倍で持ち上げるか。1 未満なら沈み、1 なら水面のすぐ下に浮き、2 なら半分沈んで浮く。 |
| `WaterDrag` | 1 /s | 体が水の速さになじむ速さ。大きいほど早く流れに乗り、早く揺れが収まる。フレームレートよりかなり小さく（たとえば 10 未満に）する。 |
| `PointCounts` | 2 × 2 × 2 | メッシュを囲む箱の、X、Y、Z の向きの点の数（それぞれ 1 から 8）。多いほど水によく沿い、そのぶん重くなる。 |

| したいこと | 変えるもの |
|---|---|
| 低く浮かせる、高く浮かせる | `Buoyancy`（小さく、大きく） |
| 早く流れに乗せる、早く落ち着かせる | `WaterDrag` を大きく |
| 波でなめらかに傾ける | `PointCounts` を多く |

丸い体（丸太、ボール）は、箱の角も体の一部として数えるので、形から考えるより少し高く浮きます。
力は質量に比例させているので、質量を変えても、浮き方は変わりません。

粒子（たとえば Niagara）は、このコンポーネントでは扱いません。[Niagara の粒子](#niagara-の粒子)を参照してください。

## Niagara の粒子

Niagara のコンポーネントを持つ Actor に、`UFudoNiagaraParametersComponent`（FudoNiagara モジュール）を足します。
Play の開始時に、User パラメータ `FudoWaterSurface` を持つそれぞれの Niagara のシステムに、水を渡します。

| User パラメータ | 型 | 値 |
|---|---|---|
| `FudoWaterSurface` | Texture | 水面のテクスチャ（チャンネルは[水を描く](#水を描く)を参照） |
| `FudoWaterBoundsMin` | Position | 範囲の、X と Y が最も小さい角（cm）。Z は 0 |
| `FudoWaterBoundsSize` | Vector 2D | 範囲の X と Y の大きさ（cm） |
| `FudoWaterFullyWetDepth` | Float | 岸の近くで、列が十分に濡れているとみなす深さ（cm） |

システムの中で、Texture Sample のデータインターフェースを使い、UV
`(Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize` で `FudoWaterSurface` を読みます。たとえば、水位より下の粒子を押し上げ、速さで運ぶのに使います。
この式はワールド空間の位置を使うので、エミッターの Local Space はオフのまま（初期値）にするか、先に位置をワールド空間に直します。
同じコンポーネントは、`FudoWindVelocity` を持つシステムには、風も渡します。
Play の開始後に、Actor が Niagara のコンポーネントを足したり、そのシステムを変えたりしたら、`UpdateNiagaraComponents()` を呼びます。

データインターフェースがテクスチャを読めるのは GPU のシミュレーションだけなので、GPU のエミッターを使います。

テクスチャを1回読むと、粒子の周りの列が混ざります。岸の近くでは、乾いた列の地面も混ざるので、その水位に置いた粒子は、水の上に留まらず、岸に沿って上がってしまいます。
水の上にあるものには、粒子の周りの4列を読み、`FudoWater.ush` の `FudoWaterBlendOnSurface` で混ぜます。
この関数は、周りに十分に濡れた列があるあいだは、乾いた列の地面を水位に混ぜず、周りの列が浅くなって乾くにつれてだけ、混ぜ戻します。
Custom HLSL ノードでは、`FudoWater.ush` ではなく `/Plugin/Fudo/FudoWaterColumns.ush` を、Virtual Include File Paths に足します。
Niagara はノードを CPU 用にもコンパイルし、そこでは `FudoWater.ush` のテクスチャを読む関数がコンパイルできないためです。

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

システムが `Particles.Velocity` と `Particles.Position` を自分で設定して、粒子を水や地面の上に戻すなら、
`Solve Forces and Velocity` の後ではなく、前で設定します。
ソルバーの後で設定すると、最適化されたシステムのビルド（ゲームと、Niagara エディタでシステムを閉じたときの Play）では、ソルバーが書いた値が残らず、粒子がほとんど動きませんでした。
Niagara エディタでシステムを開いているときは、正しく見えていました。
Niagara エディタで最適化されたビルドを見るには、Performance モードをオンにします。

## 単位と軸

| | Unreal Engine（このページ、プラグイン） | Fudo のコア |
|---|---|---|
| 長さ | cm | m |
| 速さ | cm/s | m/s |
| 足す水の体積 | m³（`CubicMeters`） | m³ |
| 軸 | Z が上、X が前、Y が右 | 同じ |

Project Settings の設定は、コアと同じくメートルで、名前か単位にそう書いてあります。

## サンプルのマップ

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) のプロジェクトにあります。

| マップ | 見られるもの |
|---|---|
| `L_FudoWater` | Fudo の地形で作ったプールとダム。数秒後にダムが開き、水が坂を流れ下る。 |
| `L_FudoCapture` | 地形に取り込んだふつうのレベルに沿って流れる水。取り込みは、エディタでベイクしてある。 |
| `L_FudoBuoyancy` | プールに浮かび、ダムを通って運ばれる丸太と箱。プール、壁、岩は、コリジョンのあるメッシュ。 |
| `L_FudoNiagara` | 湧き出しから流れ出て、岩のあいだを曲がりながら排水まで流れる川と、それを流れ下る Niagara の葉。 |

Play 中は、マウスの左ボタンで掘り、右ボタンで物質を置き、F でカメラの向いた先に水を足します。

## 制限とトラブルシューティング

| 症状 | 原因 | どうするか |
|---|---|---|
| 水がまったくない（`GetWater` が null） | レベルに `AFudoWaterArea` がないか、設定が正しくない | 水の範囲を置く。設定のエラーをログで確かめる。 |
| ある位置に足した水が出てこない | 位置が範囲の外か、体積が 0 以下 | `EnqueueAdd` が false を返し、理由をログに出す。`IsInArea` で確かめる。 |
| 湧き出しや排水が置かれない | 箱が範囲の外まで出ているか、列より細い | `AddSource` と `AddDrain` が 0 を返し、理由をログに出す。箱を範囲の中に収め、少なくとも列1つ分の幅にする。 |
| 水がレベルを無視して流れる | レベルが地形に取り込まれていない | 固体の物質を設定した `AFudoCaptureArea` で覆う。メッシュには、シンプルなコリジョンがあり、Movable ではなく、WorldDynamic をブロックする必要がある。 |
| 水が薄い壁を通り抜ける | 壁が列より薄く、取り込みで漏れた | 取り込んだ壁は、触れるセルをすべて埋めるので、壁にシンプルなコリジョンがあり、取り込みの範囲の中にあるかを確かめる。 |
| 水が見えない壁で止まる | 水の範囲の端に着いた | 範囲を大きくする。 |
| 橋の下やトンネルの中に水がない | 列ごとに地面は1つで、水はいちばん高い固体のセルの上に乗る | まだ対応していない。 |
| 浮いている体が床を突き抜ける | 床が Fudo の地形にしかない | レベルに本物のコリジョンを持たせる。Fudo の地形は、物理のコライダーではない。 |
| 変えたメッシュが反映されない | 地形がベイクしてあるか、Play の開始時に取り込んだ | もう一度ベイクする（`AFudoBakedTerrain`）か、ゲーム中に `UFudoTerrain` で地形を編集する。 |
| ワールドが実際の時間より遅く進む | フレームに、`MaxStepsPerFrame` 回のステップより長くかかっている | 範囲を小さくする、列を大きくする、または `StepsPerSecond` を下げる。 |

## 作業中のもの

- **波紋**：何かが水に触れた場所を伝え、そこに波紋を描く。
