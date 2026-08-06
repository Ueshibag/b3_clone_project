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
