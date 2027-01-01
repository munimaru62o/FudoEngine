# 処理時間の計測

[English](Usage.md) | 日本語

Fudo ワールドの 1 ステップはいくつかのパート（地形の編集、水、風、およびそれぞれの内部処理）に分割されており、ワールドは各パートの開始と終了をプロファイラに通知します。  
Unreal では、プラグインがこれらを stat システムおよび Unreal Insights に渡すため、ゲーム実行中に各パートの所要時間を確認できます。

## Unreal での計測

### stat Fudo

プレイ中にコンソールで次のように入力します。

```
stat Fudo
```

フレーム内での各パートの所要時間と実行回数が一覧表示されます。  
1 フレーム中にワールドのステップが複数回実行されることがあり（プロジェクト設定の `MaxStepsPerFrame` まで）、それらの時間は合算されます。  
風は一部のステップでのみ進む場合があるため（`WorldDesc::StepSeconds` を参照）、`Fudo Wind Step` とその内部パートは表示されたり消えたりすることがあります。  
`Fudo Wind Obstacles` は毎ステップ実行されます。  
`Fudo Water Textures` はステップの一部ではありません。フレーム内のステップがすべて終わった後に、プラグインが変化した水を表示用のテクスチャへ書き込む処理です。  
`Fudo Wind Texture` は、風について同じことを行う処理です。風が進行したフレームで、かつテクスチャが使われている場合（Niagara など）にのみ現れます。

### Unreal Insights

各パートは Unreal Insights のタイムライン上でも CPU イベントとして記録され、実行構造に合わせてネストされます。

```mermaid
flowchart LR
    A[Fudo World Step] --> B[Fudo Terrain Edits]
    A --> C[Fudo Water Ground]
    A --> D[Fudo Wind Obstacles]
    A --> E[Fudo Water Step]
    A --> F[Fudo Wind Step]
    E --> E1[Fudo Water Flows]
    E --> E2[Fudo Water Move]
    F --> F1[Fudo Wind Advect]
    F --> F2[Fudo Wind Divergences]
    F --> F3[Fudo Wind Pressure]
    F --> F4[Fudo Wind Velocities]
```

これらを記録するには、CPU チャンネルを有効にしてゲームまたはエディタを起動するか（例：`-trace=default,cpu`）、エディタの Trace メニューで CPU チャンネルをオンにしてから、トレースを Unreal Insights で開きます。  
タイムラインを見ることで、たとえば風が実行されたフレームなど、どのフレームが遅いのかを確認できます。

どちらも Shipping ビルドからは除外されます。

## Unreal 以外での利用

ホスト側は `fudo::world::WorldDesc::Profiler` に、パートの開始用と終了用の 2 つの関数を渡します。  
これらの関数とそれらのコンテキストは、ワールドが存在する間ずっと有効なままである必要があります。  
これらはパートを実行するスレッド上で呼び出されるため、ワールドが複数スレッドでステップ実行される可能性がある場合はスレッドセーフである必要があり、スレッドごとに開いているパートを分けて管理する必要があります。`EndScope` はどのスレッドからでもではなく、**自身のスレッド上で**最後に開始されたパートを終了します。
