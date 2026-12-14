# Промпты для референсов и 3D-моделей

Промпты написаны по-английски: генераторы (Midjourney, DALL·E, Flux, SDXL, Meshy, Tripo, Rodin, Hunyuan3D)
понимают английский лучше. Пояснения — по-русски.

## Как пользоваться
1. **2D-референс.** Вставь общий стиль и промпт объекта в генератор картинок. Для персонажей и зверей
   добавляй «T-pose / side view turnaround»: такие картинки удобно потом отдавать в 3D-генератор (image-to-3D).
2. **3D-модель.** Возьми готовую картинку (image-to-3D) или 3D-промпт (text-to-3D). Затем в Blender:
   - уменьши число полигонов до бюджета (Decimate);
   - запеки текстуру в **128×128** или **256×256**, фильтр Nearest;
   - выставь **масштаб в сантиметрах** (Unit Scale 0.01 или экспорт FBX со Scale 1.0 и Apply Transform);
   - направь модель **лицом/дверью в +X**;
   - поставь **pivot (начало координат) на землю**, по центру между ног или под центром дома.
3. Импортируй FBX в UE в папку **`/Game/Environment/Meshes/`** под точным именем из таблицы ниже.
   Игра сама найдёт модель и подставит её вместо фигур-заглушек. Перекомпилировать код не нужно.
   - Материал можно взять от `MI_Plain` (на основе `M_PS1`) и подставить свою текстуру в параметр `Tex`.
   - Если у модели есть коллизия (хижина, печь), включи в импорте *Generate Missing Collision*
     или сделай простые коробки `UCX_`.

### Общий стиль (вставлять в начало каждого 2D-промпта)
```
PS1-era survival horror game asset, low-poly 1998 aesthetic, chunky polygons, 128px dithered textures,
nearest-neighbour pixelated look, muted desaturated palette, cold blue moonlight, snowy Siberian mountain
night, film grain, eerie, unsettling, concept art sheet, neutral grey background
```

### Общие требования к 3D (дописывать в каждый 3D-промпт)
```
low poly game-ready model, PS1 style, single mesh, clean quads, flat-shaded, 128x128 pixel texture,
no transparency, real-world scale, standing on ground plane, facing +X, A-pose or neutral pose
```

## Таблица моделей

| Имя ассета | Что это | Размер (см) | Полигоны | Pivot / ориентация |
|------------|---------|-------------|----------|--------------------|
| `SM_Skinwalker` | Скинволкер, настоящий облик | рост 230–260 | 1500–2500 | ноги на 0, лицом +X |
| `SM_Player` | Игрок в парке (цвет красит игра) | рост 180 | 800–1500 | ноги на 0, лицом +X |
| `SM_Grandpa` *(на будущее)* | Дед Семён | рост 170 | 800–1500 | ноги на 0, лицом +X |
| `SM_Deer` | Олень (самец с рогами) | длина 170, высота 156 (с рогами) | 400–800 | копыта на 0, морда +X |
| `SM_Rabbit` | Заяц-беляк | длина 45, высота 40 | 150–300 | лапы на 0, морда +X |
| `SM_Fox` | Рыжая лиса | длина 90 (без хвоста), высота 56 | 300–600 | лапы на 0, морда +X |
| `SM_Elk` | Лось | длина 280, высота 224 | 600–1000 | копыта на 0, морда +X |
| `SM_Wolf` | Серый волк | длина 140, высота 90 | 400–800 | лапы на 0, морда +X |
| `SM_Cabin` | Хижина деда | снаружи ~700×600, внутри 600×500, высота до конька ~420 | 1500–3000 | пол на 0, центр пола, дверь в +X |
| `SM_Stove` | Чугунная печь-буржуйка | 90×80×95, труба до 380 | 200–400 | дно на 0, дверца в +X |
| `SM_Woodpile` | Поленница под навесом | 200×80×140 | 200–500 | низ на 0, лицевая сторона +X |
| `SM_Hide` | Первая шкура на раме из жердей | 120 шириной, 150 высотой, рама 260 | 300–600 | низ на 0, шкура смотрит в +X |
| `SM_HouseA`, `SM_HouseB` | Дома посёлка (сейчас есть, можно заменить) | ~800×600 | 800–2000 | пол на 0 |
| `SM_Car` | Машина (сейчас есть) | 440×180 | 800–1500 | колёса на 0, капот +X |

> Сейчас игра подхватывает такие пользовательские модели: `SM_Cabin`, `SM_Stove`, `SM_Woodpile`, `SM_Hide`,
> `SM_Deer`, `SM_Rabbit`, `SM_Fox`, `SM_Elk`, `SM_Wolf`.
> Модели `SM_Player`, `SM_Skinwalker`, `SM_Car`, `SM_HouseA/B` уже есть (их строит Blender-скрипт),
> и их можно переимпортировать поверх.
> Модели зверей статичные: игра только покачивает их и подбрасывает зайца. Ноги рисовать стоящими.

---

## 1. Скинволкер — `SM_Skinwalker`

**2D-референс:**
```
[STYLE] full body character turnaround (front, side, back) of a skinwalker: emaciated humanoid creature
2.4 meters tall, unnaturally long thin limbs, digitigrade deer-like hind legs ending in black hooves,
wearing a rotting deer hide draped over its shoulders like a cloak, deer skull worn as a mask with
one broken antler, hollow eye sockets with tiny glowing amber pupils, grey-brown leathery skin pulled
tight over ribs, elongated clawed fingers reaching its knees, slightly hunched, tufts of matted fur,
bone fetish necklace, unsettling stillness
```
**3D (text-to-3D):**
```
tall emaciated humanoid monster with deer skull mask and broken antler, rotting deer-hide cloak,
long thin arms with claws, digitigrade legs with hooves, hunched posture, [3D REQUIREMENTS], height 250 cm
```
**Его же «звериный» вариант** (для концепта): `same deer as normal but 12% bigger, standing perfectly still,
staring at camera, faint glowing amber eyes, slight human-like smile, uncanny`.

## 2. Игрок — `SM_Player`
```
[STYLE] full body turnaround of a young adult survivor in a bulky 90s winter parka with fur-trimmed hood
(hood down), knitted hat, scarf over chin, padded snow pants, heavy boots, mittens, small backpack,
plain white/light-grey parka so it can be recoloured in game, neutral A-pose, no face details beyond
simple PS1 face texture
```
3D: `90s winter parka survivor, fur hood, knit hat, scarf, snow boots, backpack, light grey clothing, [3D REQUIREMENTS], height 180 cm`

## 3. Дед Семён (портрет для меню, записок и будущей модели)
```
[STYLE] portrait of an old Siberian hunter in his 70s, weathered face, white beard with frost, deep-set
tired eyes, ushanka fur hat with ear flaps, patched sheepskin coat (tulup), old hunting rifle on the
shoulder, holding a battered military radio with antenna, warm stove light from one side, cold blue
from the other
```
Фото на стене хижины: `faded 1980s photograph of an old man with grandchildren in front of a log cabin, snow, polaroid, scratched`.

## 4. Звери

**Олень — `SM_Deer`**
```
[STYLE] side view and 3/4 view of a red deer stag in winter coat, thick neck mane, 8-point antlers,
snow on its back, standing still, low poly
```
3D: `red deer stag with antlers, winter coat, standing, [3D REQUIREMENTS], body length 170 cm, height 156 cm including antlers`

**Заяц — `SM_Rabbit`**
```
[STYLE] side view of a mountain hare in white winter coat, black ear tips, sitting upright, alert, low poly
```
3D: `white mountain hare sitting, black ear tips, [3D REQUIREMENTS], length 45 cm, height 40 cm`

**Лиса — `SM_Fox`**
```
[STYLE] side view of a red fox in thick winter fur, bushy tail with white tip, black legs, standing, low poly
```
3D: `red fox, thick winter fur, bushy white-tipped tail, standing, [3D REQUIREMENTS], length 90 cm body, height 56 cm`

**Лось — `SM_Elk`**
```
[STYLE] side view of a Eurasian moose bull, huge palmate antlers, long face, dewlap, dark brown coat,
long legs, snow on back, low poly
```
3D: `moose bull with palmate antlers, dark brown, long legs, standing, [3D REQUIREMENTS], length 280 cm, height 224 cm`

**Волк — `SM_Wolf`**
```
[STYLE] side view of a grey Siberian wolf, thick winter coat, lowered head, yellow eyes, staring,
standing, low poly
```
3D: `grey wolf, thick winter coat, head slightly lowered, standing, [3D REQUIREMENTS], length 140 cm, height 90 cm`

## 5. Хижина деда — `SM_Cabin`
**2D (снаружи):**
```
[STYLE] small Russian log cabin (izba) deep in a snowy pine forest at night, round logs with notched
corners, steep gable roof with heavy snow, small covered porch with 3 steps, one door on the gable end,
two small windows glowing warm orange, stovepipe chimney with thin smoke, woodpile under a lean-to by
the porch, old lantern on a pole, footprints in snow
```
**2D (внутри):**
```
[STYLE] interior of a cramped log cabin at night, cast-iron pot-belly stove in the corner with glowing
door, wooden table with an open diary and a kerosene lamp, two bunk beds with wool blankets, shelves
with jars, hunting traps and a rifle on the wall, old military radio, deer antlers above the door,
frost on small windows
```
**3D:**
```
small log cabin, round logs, gable roof with snow, porch with steps, open doorway on +X gable side,
hollow interior with floor (6 x 5 m inside), two small windows (holes), [3D REQUIREMENTS],
outer size 700 x 600 cm, ridge height 420 cm, floor at Z=0
```
Важно: внутри должно быть пусто и проходимо. Печь, стол и поленница — отдельные модели (печь и поленницу игра ставит сама).
Дверной проём — минимум 120 см шириной и 210 см высотой.

## 6. Печь — `SM_Stove`
```
[STYLE] cast-iron pot-belly wood stove, square body, small door with grille on front, short legs,
round stovepipe going up, soot stains, rust spots, low poly prop
```
3D: `cast iron wood stove with front door and tall round stovepipe, [3D REQUIREMENTS], body 90x80x95 cm, pipe top at 380 cm, door facing +X`

## 7. Поленница — `SM_Woodpile`
```
[STYLE] stacked firewood logs under a small wooden lean-to roof with snow, axe stuck in a chopping
block next to it, low poly prop
```
3D: `stacked split firewood under small lean-to roof, chopping block with axe, [3D REQUIREMENTS], 200x80x140 cm`

## 8. Логово и первая шкура — `SM_Hide`
**2D (логово):**
```
[STYLE] skinwalker lair in a dark forest clearing on a mountain slope, ring of tall wooden poles with
animal skulls and bones tied with rope, a wooden frame with a huge stretched ancient hide (half deer,
half human), scattered bones and antlers in snow, dead trees, faint red glow, ritual atmosphere
```
**3D (шкура на раме):**
```
large stretched rawhide on a rough wooden pole frame, hide shape half deer half human, stitched,
dark leathery, deer skull on top of frame, [3D REQUIREMENTS], hide 120 cm wide 150 cm tall, frame height 260 cm, hide facing +X
```
Кости на шестах (тотемы, пока делаются из фигур): `wooden pole 250 cm with tied deer skull and bones, rope, low poly prop`.

## 9. Посёлок
**Дома (`SM_HouseA`, `SM_HouseB`):**
```
[STYLE] abandoned wooden house in a Siberian mountain village, painted carved window frames (nalichniki),
peeling blue/green paint, pitched tin roof with snow, small fenced front yard, dark windows, one candle
burning in a window
```
**Атмосфера посёлка:**
```
[STYLE] empty snowy mountain village at night, 10 wooden houses along a single road, broken street lamp,
well with a bucket, a stag standing motionless in the middle of the road staring at the viewer, no people
```

## 10. Мелкие предметы (на будущее)
- **Записка:** `handwritten note pinned to a wooden post with a rusty nail, cyrillic handwriting, ink smudges, frost`
- **Свеча в банке:** `candle in a glass jar on snow, warm flicker`
- **Рация:** `old Soviet military field radio, olive green, handset on coiled cord, antenna`
- **Факел:** `wooden torch wrapped in cloth, burning`
- **Бочка-костёр:** `rusty oil drum with fire inside, holes punched in sides`

## 11. Ключевые арты (обложка, меню)
```
[STYLE] key art: four friends in colourful 90s parkas (red, blue, yellow, green) huddled with a single
torch in a dark snowy forest; behind them, between pine trees, a tall gaunt figure with a deer skull
watches; in the distance a log cabin with one glowing window; title space at top
```
```
[STYLE] key art: a deer standing in the snowy forest, its shadow on the snow is a tall humanoid with antlers
```
