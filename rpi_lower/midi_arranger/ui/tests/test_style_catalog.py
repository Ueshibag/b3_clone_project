"""Tests de main_window.load_style_catalog -- fichier absent, JSON invalide,
chargement normal. N'a pas besoin de QApplication (fonction pure sur le
système de fichiers)."""

from __future__ import annotations

import json

import dashboard_ui.main_window as mw


def test_catalogue_absent_renvoie_dict_vide(monkeypatch, tmp_path):
    faux_chemin = tmp_path / "styles_catalog.json"  # n'existe pas
    monkeypatch.setattr(mw, "_CATALOG_PATH", faux_chemin)

    catalog = mw.load_style_catalog()

    assert catalog == {}


def test_catalogue_json_invalide_renvoie_dict_vide(monkeypatch, tmp_path):
    faux_chemin = tmp_path / "styles_catalog.json"
    faux_chemin.write_text("{ ceci n'est pas du JSON valide")
    monkeypatch.setattr(mw, "_CATALOG_PATH", faux_chemin)

    catalog = mw.load_style_catalog()

    assert catalog == {}


def test_catalogue_valide_est_correctement_charge(monkeypatch, tmp_path):
    faux_chemin = tmp_path / "styles_catalog.json"
    faux_chemin.write_text(json.dumps({
        "families": {
            "Blues & Soul": [
                {"id": "Chicago12bar", "name": "Chicago 12 Bar",
                 "instrument_groups": [
                     {"group": "DRUMS", "instruments": ["DRUMS"]},
                     {"group": "BASS", "instruments": ["BASS"]},
                     {"group": "OTHERS", "instruments": ["GUITAR"]},
                 ]},
                {"id": "BarryDisco", "name": "Barry Disco",
                 "instrument_groups": [
                     {"group": "DRUMS", "instruments": ["DRUMS"]},
                     {"group": "BASS", "instruments": ["BASS"]},
                     {"group": "OTHERS", "instruments": ["GUITAR", "PIANO", "STRINGS"]},
                 ]},
            ]
        }
    }))
    monkeypatch.setattr(mw, "_CATALOG_PATH", faux_chemin)

    catalog = mw.load_style_catalog()

    assert list(catalog.keys()) == ["Blues & Soul"]
    assert catalog["Blues & Soul"][0] == (
        "Chicago12bar", "Chicago 12 Bar",
        [("DRUMS", ["DRUMS"]), ("BASS", ["BASS"]), ("OTHERS", ["GUITAR"])],
    )
    assert catalog["Blues & Soul"][1][0] == "BarryDisco"


def test_catalogue_avec_plusieurs_familles(monkeypatch, tmp_path):
    faux_chemin = tmp_path / "styles_catalog.json"
    faux_chemin.write_text(json.dumps({
        "families": {
            "Blues & Soul": [{"id": "A", "name": "A", "instrument_groups": []}],
            "Bossa Nova": [{"id": "B", "name": "B", "instrument_groups": []}],
        }
    }))
    monkeypatch.setattr(mw, "_CATALOG_PATH", faux_chemin)

    catalog = mw.load_style_catalog()

    assert set(catalog.keys()) == {"Blues & Soul", "Bossa Nova"}
