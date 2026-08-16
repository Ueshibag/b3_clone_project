# Décisions de conception (ADR)

Ce dossier consigne les choix structurants prix au fil du projet, pour garder
une trace des raisons derrière chaque décision (utile quand on reprend le
projet plusieurs semaines après).

Décisions déjà actées (voir docs/specs/spec_detecteur_accords.md §8) :
- Convention slash chord : Dm7/G plutôt que G7sus4
- Pédalier exclu de la détection d'accord
- Mode "accord figé" (sustain_mode) activable/désactivable via OSC
- Accord effacé (sustain_mode=false) : batterie/basse continuent sur le
  dernier accord connu, piano/guitare/cordes suspendus (décision à formaliser
  précisément lors de la conception du pattern_sequencer)

## Flux de conversion .STY (voir sty_conversion_workflow.md)

- L'étape "hypothèse `Program_c`" (identification préalable des canaux avant
  écoute) a été retirée du flux : dès lors que l'écoute par canal isolé se
  fait systématiquement sur tous les canaux, elle n'apportait aucune
  précision supplémentaire — seulement un gain de rapidité marginal. Les cas
  ambigus (piano vs guitare de comping) se tranchent à l'oreille (densité de
  l'accord, étendue du registre) plutôt que par une métadonnée Yamaha pas
  toujours fiable.

## Regroupement des boutons de contrôle du dashboard (dashboard_group)

- Le dashboard n'affiche **jamais plus de 3 boutons** de contrôle
  instrument (DRUMS / BASS / OTHERS), quelle que soit la richesse réelle
  de l'accompagnement (ex. BluesRock, 8 canaux distincts identifiés à
  l'oreille) — sinon trop de boutons ON/OFF individuels pour rester
  utilisable sur l'écran 7".
- La richesse musicale n'est PAS sacrifiée : chaque instrument réel garde
  son propre pattern, son propre `humanize`, son propre rôle harmonique
  côté moteur. Seul le **contrôle depuis le dashboard** est groupé — un
  clic sur OTHERS envoie une commande OSC distincte à chaque instrument
  réel du groupe (guitare+piano+cordes, par ex.), le moteur continue de
  les traiter individuellement.
- Compromis assumé : impossible de couper/régler un seul instrument au
  sein d'un groupe depuis le dashboard (ex. piano seul dans OTHERS) — le
  groupe entier réagit ensemble. Pas de contrôle individuel caché prévu.
- Alternative envisagée et écartée : fusionner les canaux Rhythm1+Rhythm2
  (8+9) au niveau MIDI/pattern plutôt que de grouper au niveau de
  l'affichage. Écartée car ça perdrait un `humanize`/volume distinct par
  canal, et risquerait de corrompre le résultat si les deux canaux
  n'utilisent pas la même convention de kit de batterie (Yamaha utilise
  parfois des kits personnalisés, pas toujours le mapping GM standard).
- Mécanisme : chaque instrument de `style.json` déclare un champ
  `"dashboard_group"` (`"drums"`/`"bass"`/`"others"`) ; le champ est requis
  — son absence classe l'instrument dans `"others"` avec un avertissement
  de `scripts/generate_styles_catalog.py` plutôt qu'un plantage (voir
  `sty_conversion_workflow.md`, étape 6).
