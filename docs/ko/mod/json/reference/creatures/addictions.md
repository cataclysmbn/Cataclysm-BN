# 중독 종류

중독 종류는 캐릭터가 음식(아이템의 `"addiction_type"`), 직업(`"addictions"`), Lua(`Character:add_addiction`)로 얻는 중독을 정의합니다. 기본 종류는 `data/json/addiction_types.json`에 있습니다.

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

## 필드

| 식별자              | 설명                                                                                                                                        |
| ------------------- | ------------------------------------------------------------------------------------------------------------------------------------------- |
| id                  | (_필수_) 고유 문자열 id. 아이템, 직업, Lua는 이 id로 종류를 가리킵니다.                                                                     |
| name                | (_필수_) 추모 기록의 "Became addicted to ____." 문장에 들어갈 이름.                                                                         |
| description         | (_필수_) 캐릭터 상태 화면에 표시할 효과.                                                                                                    |
| withdrawal_name     | (_선택_) 캐릭터 상태 화면에 표시할 금단 증상 이름. 예: "Nicotine Withdrawal". 기본값은 `name`.                                              |
| craving_morale      | (_선택_) 갈망에 쓸 사기 종류. 예: `morale_craving_nicotine`.                                                                                |
| on_withdrawal       | (_선택_) `"lua:NAME"`: 금단 중에 기본 동작 대신 `game.addiction_functions["NAME"]`를 실행합니다. `lua:`로 시작해야 합니다.                  |
| sated_time          | (_선택_) 한 번 섭취한 뒤 금단이 시작될 때까지의 시간. 예: `"1 day"`. 기본값은 기존과 같은 `"2 hours"`.                                      |
| withdrawal_interval | (_선택_) 금단 효과 사이의 최소 간격. 예: `"6 hours"`. 기본값 `"0 turns"`는 금단 중에 매 턴 금단 효과(Lua 콜백 또는 기본 동작)를 실행합니다. |

기본 종류에는 내장된 금단 효과가 있습니다. 다른 종류는 `on_withdrawal`로만 금단 효과를 줄 수 있습니다. 콜백 인자는 Lua 쿡북의 "사용자 정의 중독 종류"를 보세요.

저장된 캐릭터는 중독을 id로 기억합니다. 모드를 제거해서 종류가 없어지면 캐릭터를 불러올 때 그 중독을 지웁니다.
