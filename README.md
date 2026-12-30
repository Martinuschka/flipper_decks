# flipper_decks
App for the flipper zero, that can load *.tsv files (decks). Used for learning material like languages etc.

Controls:
- On start, select a `.tsv` deck from `/ext/apps_data/flipper_decks`.
- Press Up, Down or OK to reveal the answer.
- Press Right for a new random card.
- Press Left to revisit an earlier card.
- Press Back to exit.

## decks (*.tsv)
- UTF-8
- comments with # at beginning
- Tab delimiter (question / answer)

### example

```
# Deck: Englisch Example
# Vokabel<TAB>Übersetzung
house	Haus
to borrow	(sich) leihen
bright	hell; klug
```

## screenshot
![flipper_decks_ui](screenshots/flipper_decks_ui.png)

## ufbt (micro Flipper Build Tool)
This app was build for the momentum firmware (mntm-012):
[GitHub](https://github.com/Next-Flip/Momentum-Firmware)

```bash
ufbt update --hw-target=f7 --url=https://github.com/Next-Flip/Momentum-Firmware/releases/download/mntm-012/flipper-z-f7-sdk-mntm-012.zip
```
