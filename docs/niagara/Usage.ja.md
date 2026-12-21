# Niagaraでの水と風の使い方

[English](Usage.md) | 日本語

このページでは、NiagaraのパーティクルからFudoの水と風を読み取る方法を説明します。アクターやシステムに追加するもの、サンプリング方法、使用時の注意点について解説します。

水と風そのものの設定方法については、[水の使い方](../water/Usage.ja.md)および[風の使い方](../wind/Usage.ja.md)を参照してください。

https://github.com/user-attachments/assets/88b5f7dc-06b1-4b5f-9bce-3efaad3767a3

*岩の間を曲がりくねって流れる川に沿って、葉が浮かんでいます。NiagaraシステムがFudoから水の情報を取得しています。*

- [利用できる機能](#利用できる機能)
- [クイックスタート](#クイックスタート)
- [ユーザーパラメータ](#ユーザーパラメータ)
- [水の読み取り](#水の読み取り)
- [水面に浮かべる](#水面に浮かべる)
- [風の読み取り](#風の読み取り)
- [サンプルシステム](#サンプルシステム)
- [制限事項とトラブルシューティング](#制限事項とトラブルシューティング)

## 利用できる機能

- アクターが持つNiagaraシステムに、水と風の情報をテクスチャおよびそれぞれの適用範囲として渡すコンポーネント。
- 水は2Dテクスチャとして取得できます（各カラムの水位、深さ、速度）。風はボリュームテクスチャとして取得できます（各セルの風速）。
- 浮遊するパーティクルが岸辺付近でも水面に留まるようにするためのシェーダー関数。

Fudo自体がパーティクルを移動させることはありません。Niagaraシステムがテクスチャを読み取り、その情報をもとに処理を決定します。  
例えば、葉を水流や風に乗せて移動させることができます。

## クイックスタート

```mermaid
flowchart LR
    Water["UFudoWater<br/>水面テクスチャ"] --> Component["UFudoNiagaraParametersComponent<br/>アクターに追加"]
    Wind["UFudoWind<br/>風速テクスチャ"] --> Component
    Component -- "FudoWater…<br/>FudoWind…" --> System["Niagaraシステム<br/>(GPU Emitter)"]
```

1. **GPU Emitterを使用する：** Data Interfaceがテクスチャを読み取れるのは、GPUシミュレーションのみです。
   また、以下のUV座標ではワールド空間の位置を使用するため、Local Spaceはオフにしてください（デフォルト設定です）。
2. **コンポーネントを追加する：** Niagaraコンポーネントを持つアクターに、`UFudoNiagaraParametersComponent`（モジュール：FudoNiagara）を追加します。
3. **ユーザーパラメータを追加する：** 以下のユーザーパラメータをNiagaraシステムに追加します。ゲーム開始時に、コンポーネントは`FudoWaterSurface`（水）または`FudoWindVelocity`（風）を持つ各システムにパラメータを設定します。
   その後、アクターにNiagaraコンポーネントを追加したり、使用するシステムを変更したりした場合は、`UpdateNiagaraComponents()`を呼び出してください。

システムは水、風、またはその両方を読み取ることができます。

レベルに存在しない水や風を読み取ろうとしたシステムには、その情報は渡されません。  
この場合、警告ではなく通常のログとして出力され、システム側に設定されている値がそのまま維持されます。

## ユーザーパラメータ

**水：**

| ユーザーパラメータ | 型 | 値 |
|---|---|---|
| `FudoWaterSurface` | Texture | 水面テクスチャです。各チャンネルの内容については、[水の描画](../water/Usage.ja.md#水の描画)を参照してください。 |
| `FudoWaterBoundsMin` | Position | 領域の最小X・Y座標にある角の位置です（cm）。Zは0です。 |
| `FudoWaterBoundsSize` | Vector 2D | X・Y方向における領域のサイズです（cm）。 |
| `FudoWaterFullyWetDepth` | Float | 岸辺付近で、カラムを十分に濡れているとみなす深さです（cm）。 |

**風：**

| ユーザーパラメータ | 型 | 値 |
|---|---|---|
| `FudoWindVelocity` | Texture | 風のボリュームテクスチャです。各セルの中心におけるX・Y・Z方向の風速（cm/s）が、それぞれR・G・Bに格納されています。 |
| `FudoWindBoundsMin` | Position | 領域の最小X・Y・Z座標にある角の位置です（cm）。 |
| `FudoWindBoundsSize` | Vector | 領域のサイズです（cm）。 |

角の位置にはPosition型を使用しているため、Niagaraでは原点から離れた位置も正確に扱えます（Large World Coordinates）。  
水や風が変化しても、テクスチャ自体のオブジェクトは同じものが維持されます。そのため、Niagaraシステムは常に最新の情報を読み取ることができます。

## 水の読み取り

Texture Sample Data Interfaceを使用し、次のUV座標で`FudoWaterSurface`をサンプリングします。

```text
(Particles.Position.XY - FudoWaterBoundsMin.XY) / FudoWaterBoundsSize
```

水に関する情報を取得するだけであれば、これで十分です。  
例えば、水位より下にあるパーティクルを押し上げたり、水の速度に合わせてパーティクルを移動させたりするエフェクトに利用できます。

## 水面に浮かべる

1回のサンプリングでは、パーティクルの周囲にあるカラムの値がブレンドされます。  
しかし、岸辺付近では乾燥したカラムの地面の高さもブレンドに含まれるため、その高さにパーティクルを配置すると、岸辺に沿って上昇してしまいます。

パーティクルを水面に留めるには、周囲の4つのカラムを読み取り、`FudoWaterBlendOnSurface`を使ってブレンドしてください。

この関数は、周囲のカラムのうち少なくとも1つが十分に濡れている間は、乾燥したカラムの地面の高さを水位の計算から除外します。  
そして、周囲のカラムが浅くなり、乾燥していくにつれて、その地面の高さを徐々にブレンドへ戻します。

Custom HLSLノードで、仮想インクルードファイルパスに`/Plugin/Fudo/FudoWaterColumns.ush`を追加してください。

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

## 風の読み取り

Volume Texture Sample Data Interfaceを使用し、次のUVW座標で`FudoWindVelocity`をサンプリングします。

```text
(Particles.Position - FudoWindBoundsMin) / FudoWindBoundsSize
```

- テクスチャはセルの中心の値をブレンドしますが、`UFudoWind::FindVelocity`はセルの面の値をブレンドするため、両者の値はわずかに異なる場合があります。
- 領域外では、テクスチャは最も近い端にあるセルの値を返します。この値は環境風に近いものの、完全に同じではありません。
- 風の計算は`WindStepSeconds`ごとにしか行われないため、テクスチャの内容も時間とともに段階的に変化します。

## サンプルシステム

[FudoSampleUnreal](https://github.com/munimaru62o/FudoSampleUnreal)プロジェクトの`L_FudoNiagara`には、2つのNiagaraシステムがあります。どちらも`UFudoNiagaraParametersComponent`によって水と風の情報を受け取ります。

| システム | 動作 |
|---|---|
| `NS_FudoLeaves` | `FudoWaterBlendOnSurface`を使用して川を流れる葉を表現し、北側では風に乗って地面に沿って吹き流されます。 |
| `NS_FudoWindTracers` | 空気中を風に流される白い軌跡を表現します。障害物の周囲で風が滞留したり、流れたりする様子を確認できます。 |

## 制限事項とトラブルシューティング

| 症状 | 原因 | 対処方法 |
|---|---|---|
| パーティクルが水や風を読み取れない | EmitterがCPU上で実行されているためです。Data InterfaceはCPU上ではテクスチャを読み取れません。 | GPU Emitterを使用してください。 |
| パーティクルが別の場所の水や風を読み取ってしまう | Local Spaceが有効になっており、位置がワールド空間になっていないためです。 | Local Spaceをオフにするか、位置を事前にワールド空間へ変換してください。 |
| システムが何も受け取れない | ユーザーパラメータが存在しない、名前が間違っている、またはレベルに水や風の領域が存在しないためです。 | 上記の表に記載された名前と型、およびログを確認してください。 |
| ゲーム開始後に追加したシステムが何も受け取れない | コンポーネントはゲーム開始時にパラメータを設定するためです。 | システムを追加した後に`UpdateNiagaraComponents()`を呼び出してください。 |
| 水面に浮かぶパーティクルが岸辺に沿って上昇してしまう | 1回のサンプリングで、乾燥したカラムの地面の高さもブレンドされているためです。 | `FudoWaterBlendOnSurface`を使用して4つのカラムをブレンドしてください（[水面に浮かべる](#水面に浮かべる)を参照）。 |
| Custom HLSLノードがコンパイルできない | テクスチャを読み取る関数を含む`FudoWater.ush`をインクルードしているためです。NiagaraはCPU向けにもノードをコンパイルします。 | 代わりに`FudoWaterColumns.ush`をインクルードしてください。 |
| ゲーム中はパーティクルがほとんど動かないのに、Niagaraエディタでは正常に見える | `Solve Forces and Velocity`の後にシステムが`Particles.Velocity`または`Particles.Position`を設定しているためです。最適化ビルドでは、ソルバーが書き込んだ値が保持されません。 | ソルバーより前に値を設定してください。また、Niagaraエディタで最適化ビルドの挙動を確認するには、Performanceモードを有効にしてください。 |