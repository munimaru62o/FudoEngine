# 時間がどこにかかっているかを測る

[English](Usage.md) | 日本語

Fudo のワールドの各ステップは、いくつかの部分（地形の編集、水、風、それぞれの中の部分）に分かれています。
ワールドは、各部分の始まりと終わりを、プロファイラに知らせます。
Unreal では、プラグインがそれを stat の仕組みと Unreal Insights に渡すので、ゲーム中に各部分の時間を見られます。

## Unreal で

### stat Fudo

Play 中に、コンソールで次のように打ちます。

```
stat Fudo
```

各部分について、そのフレームでかかった時間と、実行した回数を一覧にします。
1つのフレームで、ワールドのステップを何回か進めることがあり（プロジェクトの設定の `MaxStepsPerFrame` まで）、その時間は足し合わされます。
風は一部のステップでだけ進むことがあるので（`WorldDesc::StepSeconds` を参照）、風の部分は出たり消えたりします。

### Unreal Insights

各部分は、Unreal Insights のタイムラインにも、実行の入れ子のとおりに CPU のイベントとして出ます。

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

記録するには、CPU のチャンネルをオンにしてゲームかエディタを起動するか（たとえば `-trace=default,cpu`）、
エディタの Trace のメニューで CPU のチャンネルをオンにします。その後、トレースを Unreal Insights で開きます。
タイムラインを見れば、どのフレームが遅いか（たとえば風が進むフレーム）が分かります。

どちらも、シッピングビルドには含まれません。

## Unreal の外で

ホストは、`fudo::world::WorldDesc::Profiler` に2つの関数を渡します。部分の始まりのための関数と、終わりのための関数です。
関数とその文脈は、ワールドがあるあいだ有効でなければいけません。
関数は、その部分を実行するスレッドで呼ばれます。ワールドを複数のスレッドで進めることがあるなら、スレッドセーフにする必要があります。
