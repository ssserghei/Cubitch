# Tamagotchi preview

Draws the pet (`firmware/cubitch/Pet.h`, `PetArt::draw`) on the PC, without the board.

```bash
g++ -O2 -Imock -I../../firmware/cubitch preview.cpp -o preview
./preview sheet | python3 to_sheet.py pets.png 7   # every stage, mood and hat
./preview anim  | python3 to_gif.py pet.gif 10     # a few seconds of each mood
```

Needs Pillow. The text above and below the pet is drawn by `Ui::showPet` on the cube and is not in the preview.
