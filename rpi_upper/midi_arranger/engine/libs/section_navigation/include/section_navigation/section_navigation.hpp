#pragma once
// section_navigation.hpp
//
// Fonctions pures de recherche de section par nom/lettre dans un
// cadenza::arranger::Style -- extraites de app/src/main.cpp pour etre
// testables unitairement (un espace de noms anonyme dans main.cpp ne l'est
// pas, aucun executable de test n'y a acces). Utilisees par les handlers
// StartCommand/StopCommand/FillCommand/BreakCommand/SelectMainCommand.

#include <string>

#include "Arranger/Style.h"

namespace arranger::section_navigation {

// Trouve la premiere section dont le nom commence par `prefix` (insensible
// a la casse) -- utilise pour retrouver les sections Ending/Fill/Break
// d'un style sans connaitre leur nom exact (convention Yamaha : "endingA",
// "fillAB", "fillBA", "break"...). nullptr si aucune ne correspond (~2%
// des styles de la bibliotheque de test de l'auteur de cadenza_core
// n'ont pas toutes les sections attendues -- voir IMPLEMENTED.md).
const cadenza::arranger::Section* find_section_by_prefix(
    const cadenza::arranger::Style& style, const std::string& prefix);

// Cherche un fill lie a la section actuelle (convention Yamaha "fillXY" --
// transition section X vers Y, ex. "fillBA" pour un fill menant de B vers
// A) : essaie d'abord "fill" + derniere lettre de la section courante
// (ex. "fillB..." si on est sur "mainB"), sinon retombe sur le premier
// "fill*" disponible plutot que de ne rien jouer du tout. Utilise par le
// bouton FILL manuel (ne connait qu'une section de depart, jamais de
// cible) -- voir find_transition_fill pour le cas MainX->MainY.
const cadenza::arranger::Section* find_fill_section(
    const cadenza::arranger::Style& style, const std::string& current_section_name);

// Trouve une section par prefixe + lettre EXACTE (ex. "main" + 'B' ->
// "mainB"), insensible a la casse pour la lettre recue en argument (le nom
// stocke dans le style, lui, est toujours en camelCase avec une lettre
// majuscule -- voir StyParser/decisions.md). Repli sur la variante NON
// LETTREE (ex. juste "intro", sans lettre) pour la lettre 'A' seulement --
// cas reel confirme sur BarryDisco : ce style a "intro"/"introB"/"introC",
// jamais "introA". Convention Yamaha : le premier variant est souvent
// laisse sans lettre plutot que nomme explicitement "A".
const cadenza::arranger::Section* find_section_by_letter(
    const cadenza::arranger::Style& style, const std::string& prefix, char letter);

// Cherche le fill de transition EXACT entre deux Main precis (ex. 'A'->'B'
// donne "fillAB"), et seulement a defaut retombe sur le fill "sur place"
// du Main de depart (ex. "fillAA") -- voir decision utilisateur : "un clic
// sur MainY declenche FillXY, si FillXY n'existe pas FillXX est joue a la
// place". Distinct de find_fill_section (utilise par le bouton FILL
// manuel, qui ne connait qu'une section de depart, jamais de cible).
const cadenza::arranger::Section* find_transition_fill(
    const cadenza::arranger::Style& style, char from_letter, char to_letter);

}  // namespace arranger::section_navigation
