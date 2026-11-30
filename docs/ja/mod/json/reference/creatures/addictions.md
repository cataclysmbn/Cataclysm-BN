# 依存症の種類

依存症の種類は、キャラクターが食品（アイテムの`"addiction_type"`）、職業（`"addictions"`）、Lua（`Character:add_addiction`）から得る依存症を定義します。基本の種類は`data/json/addiction_types.json`にあります。

```json
{
  "type": "addiction_type",
  "id": "nicotine",
  "name": "nicotine",
  "withdrawal_name": "Nicotine Withdrawal",
  "description": "Intelligence - 1;   Occasional cravings",
  "craving_morale": "morale_craving_nicotine"
}
```

## フィールド

| 識別子              | 説明                                                                                                                                                        |
| ------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------- |
| id                  | （_必須_）一意の文字列id。アイテム、職業、Luaはこのidで種類を指定します。                                                                                   |
| name                | （_必須_）追悼記録の文「Became addicted to ____.」に入る名前。                                                                                              |
| description         | （_必須_）キャラクターのステータス画面に表示する効果。                                                                                                      |
| withdrawal_name     | （_任意_）キャラクターのステータス画面に表示する禁断症状の名前。例: "Nicotine Withdrawal"。既定値は`name`。                                                 |
| craving_morale      | （_任意_）渇望に使う士気の種類。例: `morale_craving_nicotine`。                                                                                             |
| on_withdrawal       | （_任意_）`"lua:NAME"`: 禁断症状の間、組み込みの動作の代わりに`game.addiction_functions["NAME"]`を実行します。`lua:`で始める必要があります。                |
| sated_time          | （_任意_）1回の摂取から禁断症状が始まるまでの時間。例: `"1 day"`。既定値は従来と同じ`"2 hours"`。                                                           |
| withdrawal_interval | （_任意_）禁断症状の効果の最小間隔。例: `"6 hours"`。既定値`"0 turns"`では、禁断症状の間、毎ターン効果（Luaコールバックまたは組み込みの動作）を実行します。 |

基本の種類には組み込みの禁断症状があります。その他の種類は`on_withdrawal`でのみ禁断症状を与えられます。コールバックの引数はLuaクックブックの「カスタム依存症の種類」を参照してください。

保存されたキャラクターは依存症をidで保持します。Modを削除して種類がなくなった場合、キャラクターの読み込み時にその依存症を削除します。
