# Niagara での水と風の使い方

[English](Usage.md) | 日本語

このページでは、Niagara パーティクルが Fudo の水と風を読み取る方法を説明します。  
アクターやシステムに追加するもの、サンプリング方法、および落とし穴について扱います。  
水や風自体のセットアップ方法については、[水の使い方](../water/Usage.ja.md) と [風の使い方](../wind/Usage.ja.md) を参照してください。

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*岩の間を蛇行する川を葉っぱが流れ落ちていきます（Niagara システムが Fudo から状態を読み取り）。*

- [主な機能](#主な機能)
- [クイックスタート](#クイックスタート)
- [ユーザーパラメータ](#ユーザーパラメータ)
- [水の読み取り](#水の読み取り)
- [水上に浮かべる](#水上に浮かべる)
- [橋の下やトンネルの中](#橋の下やトンネルの中)
- [風の読み取り](#風の読み取り)
- [サンプルシステム](#サンプルシステム)
- [制限事項とトラブルシューティング](#制限事項とトラブルシューティング)

## 主な機能

- アクターが持つ Niagara システムに、水と風をテクスチャおよびそれらが覆うエリア情報として渡すコンポーネント。
- 2D テクスチャとしての水（各カラムの水位・深さ・速度）と、ボリュームテクスチャとしての風（各セルの速度）。
- 岸辺付近や橋の下、トンネルの中で、浮かぶパーティクルを水面上に保つためのシェーダー関数。

Fudo はパーティクルを移動させません。システム側がテクスチャを読み取り、たとえば流れや風に乗って葉っぱを運ぶといった処理を決定します。

## クイックスタート

```mermaid
flowchart LR
    Water["UFudoWater<br/>サーフェステクスチャ"] --> Component["UFudoNiagaraParametersComponent<br/>（アクター上）"]
    Wind["UFudoWind<br/>速度テクスチャ"] --> Component
    Component -- "FudoWater…<br/>FudoWind…" --> System["Niagara システム<br/>（GPU エミッタ）"]
```

1. GPU エミッタを使用してください。データインターフェースは GPU シミュレーションでのみテクスチャを読み取ります。  
   以下の UV はワールド空間の座標を受け取るため、Local Space はオフ（デフォルト）のままにしてください。
2. Niagara コンポーネントを持つアクターに `UFudoNiagaraParametersComponent`（`FudoNiagara` モジュール）を追加します。
3. 以下のユーザーパラメータをシステムに追加します。プレイ開始時、コンポーネントは `FudoWaterSurface`（水）または `FudoWindVelocity`（風）を持つ各システムにこれらの値を設定します。  
   その後にアクターへ Niagara コンポーネントを追加したり、システムを変更したりした場合は、`UpdateNiagaraComponents()` を呼び出してください。

1 つのシステムで水、風、またはその両方を読み取ることができます。  
レベルに存在しない方を読み取るシステムにはその値は渡されず（警告ではなくログとして出力されます）、システム内に設定された値が維持されます。

## ユーザーパラメータ

水：

| ユーザーパラメータ | 型 | 値 |
|---|---|---|
| `FudoWaterSurface` | Texture | サーフェステクスチャ（各チャンネルについては [水の描画](../water/Usage.ja.md#水の描画) を参照） |
| `FudoWaterBoundsMin` | Position | X と Y が最小となるエリアの角（cm）、Z は 0 |
| `FudoWaterBoundsSize` | Vector 2D | X および Y 方向のエリアサイズ（cm） |
| `FudoWaterFullyWetDepth` | Float | 岸辺付近でカラムが「完全に濡れている」とみなされる深さ（cm） |

橋の下、トンネル、洞窟の中の水（必要なシステムのみ。[橋の下やトンネルの中](#橋の下やトンネルの中) を参照）。  
`FudoWaterSurface` と `FudoWaterLowerPixels` の両方を持つシステムに設定されます。

| ユーザーパラメータ | 型 | 値 |
|---|---|---|
| `FudoWaterLowerPixels` | Texture | 各カラムの地面の下の水が、次の 2 つのテクスチャのどこにあるか |
| `FudoWaterLowerSurface` | Texture | 地面の下の水（チャンネルは `FudoWaterSurface` と同じ） |
| `FudoWaterLowerHeights` | Texture | その水がある高さの範囲 |

風：

| ユーザーパラメータ | 型 | 値 |
|---|---|---|
| `FudoWindVelocity` | Texture | 風のボリュームテクスチャ：R、G、B は各セル中心における X、Y、Z 方向の風速（cm/s） |
| `FudoWindBoundsMin` | Position | X、Y、Z が最小となるエリアの角（cm） |
| `FudoWindBoundsSize` | Vector | エリアのサイズ（cm） |

角の座標は Position 型であるため、原点から遠く離れた場所（Large World Coordinates）でも Niagara 側で精度が保たれます。  
水や風の変化に合わせてテクスチャが更新されるため、システムは常に最新の状態を読み取ります。

## 水の読み取り

Texture Sample データインターフェースを使い、次の UV で `FudoWaterSurface` をサンプリングします。

```
(Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize
```

水面下のパーティクルを押し上げたり、流速で運んだりするなど、水の存在を知るだけでよいエフェクトにはこれで十分です。

## 水上に浮かべる

1 回のサンプリングではパーティクル周辺のカラムがブレンドされ、岸辺付近では乾いたカラムの地面も含まれるため、その高さに置かれたパーティクルが土手に沿って上昇してしまいます。  
水面に留めるには、パーティクル周辺の 4 カラムを読み取り、`FudoWaterBlendOnSurface` でブレンドしてください。  
周囲に完全に濡れたカラムがある間は乾いたカラムの地面を高さから除外し、周辺のカラムが浅く乾いてきたときだけ地面をブレンドして戻します。

Custom HLSL ノードの仮想インクルードファイルパスに `/Plugin/Fudo/FudoWaterColumns.ush` を追加します。

```hlsl
// 入力: Surface (Texture Sample data interface), BoundsMin, BoundsSize, Location, FullyWetDepth. 出力: Water (Vector 4)
float2 columnCounts;
Surface.GetTextureDimensions(0, columnCounts);
const FFudoWaterColumnsAround around = FudoWaterGetColumnsAround((Location.xy - BoundsMin.xy) / BoundsSize, columnCounts);
float4 first, nextX, nextY, nextXY;
Surface.SampleTexture2D(around.FirstUV, 0, first);
Surface.SampleTexture2D(around.FirstUV + float2(around.Texel.x, 0), 0, nextX);
Surface.SampleTexture2D(around.FirstUV + float2(0, around.Texel.y), 0, nextY);
Surface.SampleTexture2D(around.FirstUV + around.Texel, 0, nextXY);
const FFudoWaterColumn column = FudoWaterBlendOnSurface(first, nextX, nextY, nextXY, around.Fraction, FullyWetDepth);
Water = float4(column.Level, column.Depth, column.Velocity);
```

## 橋の下やトンネルの中

`FudoWaterSurface` には、最も高いソリッドセルの上にある水だけが含まれます。橋の下ではそれが乾いた橋の上面になるため、浮かぶパーティクルはそこで沈んでしまいます。  
橋の下でも流れるようにするには、3 つの `FudoWaterLower…` パラメータをシステムに追加し、パーティクルの高さに応じて水を選びます。  
これらのテクスチャの関係については、[地面の下のパーティクル](../water/HowDrawingWorks.ja.md#地面の下のパーティクル) を参照してください。

次の Custom HLSL ノードを、[水上に浮かべる](#水上に浮かべる) のノードの代わりに使います。インクルードファイルは同じです。

```hlsl
// 入力: Surface, LowerPixels, LowerSurface, LowerHeights (Texture Sample data interface), BoundsMin, BoundsSize, Location, FullyWetDepth. 出力: Water (Vector 4)
float2 columnCounts, lowerSize;
Surface.GetTextureDimensions(0, columnCounts);
LowerSurface.GetTextureDimensions(0, lowerSize);
const float2 uv = (Location.xy - BoundsMin.xy) / BoundsSize;

// パーティクルの高さにある水：地面の下か、地面の上か
const int2 place = FudoWaterGetColumn(uv, columnCounts);
float4 pixels;
LowerPixels.LoadTexture2D(place.x, place.y, 0, pixels);
const int2 pixelG = FudoWaterGetLowerPixel(pixels.g, lowerSize);
const int2 pixelB = FudoWaterGetLowerPixel(pixels.b, lowerSize);
const int2 pixelA = FudoWaterGetLowerPixel(pixels.a, lowerSize);
float4 heightsG, heightsB, heightsA;
LowerHeights.LoadTexture2D(pixelG.x, pixelG.y, 0, heightsG);
LowerHeights.LoadTexture2D(pixelB.x, pixelB.y, 0, heightsB);
LowerHeights.LoadTexture2D(pixelA.x, pixelA.y, 0, heightsA);
const float pixel = FudoWaterChooseLowerPixel(pixels, heightsG, heightsB, heightsA, Location.z);

// パーティクル周辺の 4 カラムを、両方から読み取る
const FFudoWaterColumnsAround around = FudoWaterGetColumnsAround(uv, columnCounts);
float4 first, nextX, nextY, nextXY;
Surface.SampleTexture2D(around.FirstUV, 0, first);
Surface.SampleTexture2D(around.FirstUV + float2(around.Texel.x, 0), 0, nextX);
Surface.SampleTexture2D(around.FirstUV + float2(0, around.Texel.y), 0, nextY);
Surface.SampleTexture2D(around.FirstUV + around.Texel, 0, nextXY);
const int2 lower = FudoWaterGetFirstLowerPixel(pixel, lowerSize, uv, columnCounts);
float4 lowerFirst, lowerNextX, lowerNextY, lowerNextXY;
LowerSurface.LoadTexture2D(lower.x, lower.y, 0, lowerFirst);
LowerSurface.LoadTexture2D(lower.x + 1, lower.y, 0, lowerNextX);
LowerSurface.LoadTexture2D(lower.x, lower.y + 1, 0, lowerNextY);
LowerSurface.LoadTexture2D(lower.x + 1, lower.y + 1, 0, lowerNextXY);

const FFudoWaterColumn column = FudoWaterBlendOnSurface(
    FudoWaterChooseColumn(pixel, first, lowerFirst),
    FudoWaterChooseColumn(pixel, nextX, lowerNextX),
    FudoWaterChooseColumn(pixel, nextY, lowerNextY),
    FudoWaterChooseColumn(pixel, nextXY, lowerNextXY),
    around.Fraction,
    FullyWetDepth);
Water = float4(column.Level, column.Depth, column.Velocity);
```

- 入口でも水は滑らかにつながるため、パーティクルは川からトンネルに入り、また外へ流れ出ることができます。
- 地面の下の乾いた空間では、深さは 0、水位はどこよりもはるかに低い値になります。
- 満水のトンネルでは水位が天井の高さになるため、浮かぶパーティクルは天井に沿って流れます。
- トンネルの壁に少し入り込んだパーティクルもトンネルの水を読み取るため、壁に触れても水を見失いません。
- テクスチャから分かるのは水の場所だけです。パーティクルが壁や橋にめり込まないようにするには、Niagara のコリジョンを使用してください。

## 風の読み取り

Volume Texture Sample データインターフェースを使い、次の UVW で `FudoWindVelocity` をサンプリングします。

```
(Particles.Position - FudoWindBoundsMin) / FudoWindBoundsSize
```

- テクスチャはセルの中心同士をブレンドするのに対し、`UFudoWind::FindVelocity` はセルの面同士をブレンドするため、両者にはわずかな差が出ることがあります。
- エリア外では、最も近い側面にあるセルの値が返されます。これは環境風に近い値ですが、完全には一致しません。
- 風は `WindStepSeconds` ごとにのみ計算されるため、テクスチャは時間経過とともにステップ状（断続的）に変化します。

## サンプルシステム

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal) プロジェクトの `L_FudoNiagara` には 2 つのシステムがあり、どちらも `UFudoNiagaraParametersComponent` によって水と風が渡されます。

| システム | 動作内容 |
|---|---|
| `NS_FudoLeaves` | `FudoWaterBlendOnSurface` を使って川を流れ落ちる葉っぱ。橋の下も流れます。 |
| `NS_FudoWindTracers` | 空中の風に乗って漂う白い軌跡。<br>障害物の上での流れや失速（stalls）を確認できます。 |

## 制限事項とトラブルシューティング

| 症状 | 原因 | 対処法 |
|---|---|---|
| パーティクルが水や風を読み取らない | エミッタが CPU で動作しており、データインターフェースがテクスチャを読み取れない | GPU エミッタを使用してください。 |
| パーティクルが別の場所の水や風を読み取る | Local Space がオンになっており、座標がワールド空間になっていない | Local Space をオフにするか、事前に座標をワールド空間へ変換してください。 |
| システムに値が渡されない | ユーザーパラメータが不足しているかスペルミスがある、またはレベルに `AFudoWaterArea` や `AFudoWindArea` がない | 上記の表の名前と型、およびログを確認してください。 |
| プレイ開始後に追加したシステムに値が渡されない | コンポーネントはプレイ開始時にパラメータを設定する | 追加後に `UpdateNiagaraComponents()` を呼び出してください。 |
| 浮かぶパーティクルが土手に沿って上昇する | 1 回のサンプリングで乾いたカラムの地面までブレンドされてしまう | `FudoWaterBlendOnSurface` で 4 カラムをブレンドしてください（[水上に浮かべる](#水上に浮かべる) を参照）。 |
| 浮かぶパーティクルが橋の下やトンネルで沈む | `FudoWaterSurface` には最も高いソリッドセルの上にある水だけが含まれ、その下には水がないとみなされる | `FudoWaterLower…` のテクスチャも読み取ってください（[橋の下やトンネルの中](#橋の下やトンネルの中) を参照）。 |
| 通路がいくつも重なる場所の一部で、浮かぶパーティクルが沈む | Niagara に渡される地面の下の水は、カラムごとに最大 3 つまで | 同じ場所に重なる通路を 3 つまでにしてください。 |
| Custom HLSL ノードがコンパイルできない | テクスチャを読み取る関数を含む `FudoWater.ush` をインクルードしており、Niagara は CPU 向けにもノードをコンパイルするため | 代わりに `FudoWaterColumns.ush` をインクルードしてください。 |
| ゲーム中でパーティクルがほとんど動かないが、Niagara エディタでは正しく見える | システムが `Solve Forces and Velocity` の後に `Particles.Velocity` や `Particles.Position` を設定しており、最適化ビルドではソルバの書き込みが保持されないため | ソルバの前に設定してください。Niagara エディタで最適化ビルドの挙動を確認するには、Performance モードをオンにしてください。 |
