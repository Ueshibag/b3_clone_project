# rpi_upper/config/

Configuration système de ce Pi (pas la config des applications elles-mêmes,
qui vivent dans `setbfree_config/` ou `midi_arranger/`).

- `autostart` — lance `wlr-randr` au démarrage de la session graphique pour
  orienter l'écran DSI (rotation 180°)
- `cmdline.txt` / `config.txt` — copie de référence des fichiers de la
  partition de boot RPi5 (résolution audio/écran DSI, DAC IQAudio, UART,
  régulation radio FR...)

**Installation système, à faire une fois manuellement sur un Pi neuf**
(jamais automatisée par un script, contrairement à `deploy_upper.sh`) :

```bash
# autostart -- emplacement exact selon l'environnement de bureau utilisé
# (ex. ~/.config/lxsession/LXDE-pi/autostart sur Raspberry Pi OS avec LXDE) :
cp autostart ~/.config/lxsession/LXDE-pi/autostart

sudo cp ../scripts/rc.local /etc/rc.local && sudo chmod +x /etc/rc.local
sudo cp stopb3.service /etc/systemd/system/
sudo systemctl enable stopb3.service
```

**`cmdline.txt` et `config.txt` : NE JAMAIS copier tels quels sur un
nouveau Pi ou une nouvelle carte SD.** `cmdline.txt` contient un
`PARTUUID` propre à la carte SD d'origine (`root=PARTUUID=...`) — le
copier sur une autre carte casserait le démarrage (mauvaise partition
racine). Ces deux fichiers servent de **référence** pour les réglages
matériels à reporter manuellement (écran DSI, DAC IQAudio, UART...) dans
`/boot/firmware/cmdline.txt` / `config.txt` du Pi cible, en conservant le
`PARTUUID` déjà présent sur ce Pi précis, pas celui de cette copie.
