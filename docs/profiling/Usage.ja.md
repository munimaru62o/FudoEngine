# 処理時間の計測

[English](Usage.md) | 日本語

Fudo のワールドでは、1回のステップを複数の処理に分けて実行します。たとえば、地形の編集、水、風、それぞれの内部処理などです。  
ワールドは、各処理の開始時と終了時にプロファイラへ通知します。  
Unreal Engine プラグインでは、これらの情報を stat システムと Unreal Insights に渡すため、ゲームの実行中に各処理にかかった時間を確認できます。

## Unreal Engine での計測

### stat Fudo

ゲームのプレイ中にコンソールを開き、次のコマンドを入力します。

```text
stat Fudo
```

各処理について、フレーム内での実行時間と実行回数が表示されます。  
1つのフレーム内でワールドのステップが複数回実行されることがあります（プロジェクト設定の `MaxStepsPerFrame` で上限を指定します）。  
その場合、各ステップの処理時間は合計されます。

風は一部のステップでのみ進む場合があります（`WorldDesc::StepSeconds` を参照）。  
そのため、`Fudo Wind Step` とその内部の処理は、フレームによって表示されたり、表示されなかったりします。`Fudo Wind Obstacles` は毎ステップ実行されます。

### Unreal Insights

各処理は Unreal Insights のタイムラインにも CPU イベントとして記録されます。処理の実行順に応じて、親子関係がネストされた状態で表示されます。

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

記録するには、CPU チャネルを有効にしてゲームまたはエディタを起動します（たとえば、起動引数に `-trace=default,cpu` を指定します）。  
または、エディタの Trace メニューから CPU チャネルを有効にし、その後、記録したトレースを Unreal Insights で開きます。

タイムラインでは、どのフレームに時間がかかっているかを確認できます。たとえば、風の処理が実行されたフレームを特定できます。  
これらの計測機能は、どちらも Shipping ビルドには含まれません。

## Unreal Engine 以外での計測

ホスト側で `fudo::world::WorldDesc::Profiler` に、各処理の開始時と終了時に呼び出す2つの関数を設定します。  
これらの関数と、そのコンテキストは、ワールドが存在する間、有効な状態を保つ必要があります。

関数は各処理を実行するスレッド上で呼び出されます。  
そのため、ワールドのステップを複数のスレッドで実行する可能性がある場合は、スレッドセーフにする必要があります。  
また、開いている処理はスレッドごとに分けて管理してください。`EndScope` は、どのスレッドでもよいのではなく、同じスレッドで最後に始まった処理を終えます。