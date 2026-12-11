"""
b3_gui/gui.py

B3Gui: builds the "Registrations" and "System" tabs and wires them to the
controller, using the same public surface the controller already calls
(see the top-level b3_up_gui_pyside.py module docstring for the full list).
"""

from __future__ import annotations

import functools
import logging
import os
import threading
from typing import Optional

from PySide6.QtCore import Qt, Signal, QTimer
from PySide6.QtGui import QPixmap
from PySide6.QtWidgets import (
    QApplication, QWidget, QStackedWidget, QLabel, QPushButton, QGridLayout,
    QHBoxLayout, QVBoxLayout, QMessageBox,
)

import b3_up_controller as ctl  # noqa: E402

from .paths import BASE_DIR
from .theme import sc, vintage_font, PAL
from .common_widgets import PlateTitle, RoundedIvoryFrame
from .seven_segment import DrawbarGroupReadout
from .drawbar_buttons import DrawbarPresetButton, BankSelectButton
from .knobs import RotaryKnob, VibratoChorusSelector
from .system_status import build_system_status_grid

logger = logging.getLogger("b3clone")


class B3Gui(QWidget):
    """
    PySide6 equivalent of the customtkinter B3Gui: builds the "Registrations"
    and "System" pages and wires them to the controller, using the same
    public surface the controller already calls (see module docstring).

    Anciennement un QTabWidget (onglets Registrations/System) -- remplace
    par un QStackedWidget + navigation par swipe plein ecran (voir
    swipe_navigator.py, meme mecanisme que le Pi lower), l'ecran ne laissant
    pas la place a la fois pour des onglets ET un contenu confortable. Le
    contenu des deux pages (_build_registrations_tab/_build_system_tab)
    reste inchange -- seul le mecanisme de navigation change, voir decision
    utilisateur.
    """
    show_shutdown_sequence_requested = Signal()
    # Emis depuis n'importe quel thread (le port MIDI est lu sur son propre
    # thread par mido, voir b3_up_controller.on_midi_message) -- connexion
    # Qt automatique en file d'attente vers le thread GUI, jamais
    # manipulee directement depuis le thread MIDI. (kind, channel 1-indexe,
    # detail) -- voir system_status.MidiLogPanel.add_message.
    midi_message_received = Signal(str, int, str)
    # ("upper" | "lower", 9-char drawbars string) -- same thread-safety
    # reasoning as above: update_*_drawbars_display() is called from mido's
    # MIDI thread, so the 7-segment readouts and the "Middle C = Cx" labels
    # are only touched through this queued signal (handled by
    # _apply_drawbars_display on the GUI thread), never directly from there.
    drawbars_display_changed = Signal(str, str)
    # Vibrato/Chorus selector name ("V-1", "C-1"...) -- same reasoning: the
    # program change arrives on mido's MIDI thread.
    vibrato_chorus_changed = Signal(str)

    def __init__(self, controller: "ctl.B3Controller", parent: Optional[QWidget] = None) -> None:
        super().__init__(parent)

        self.controller = controller

        self.upper_buttons: list[QPushButton] = []
        self.lower_buttons: list[QPushButton] = []

        self._upper_group_active = "A"
        self._lower_group_active = "A"

        self._percussion_active = False

        self._apply_vintage_style()

        self.registrations_tab = QWidget()
        self.system_tab = QWidget()

        # stacked_widget expose publiquement (pas self._stacked) : App a
        # besoin de la reference pour y installer le SwipeNavigator --
        # voir app.py.
        self.stacked_widget = QStackedWidget()
        self.stacked_widget.addWidget(self.registrations_tab)
        self.stacked_widget.addWidget(self.system_tab)

        outer_layout = QVBoxLayout(self)
        outer_layout.setContentsMargins(0, 0, 0, 0)
        outer_layout.addWidget(self.stacked_widget)

        self._build_registrations_tab()
        self._build_system_tab()

        self.drawbars_display_changed.connect(
            self._apply_drawbars_display, Qt.ConnectionType.QueuedConnection)
        self.vibrato_chorus_changed.connect(
            self._apply_vibrato_chorus_display, Qt.ConnectionType.QueuedConnection)

        self.shutdown_sequence_done = threading.Event()
        self.show_shutdown_sequence_requested.connect(
            self._show_shutdown_sequence, Qt.ConnectionType.QueuedConnection)

        # Link the controller LAST: set_gui() replays the MIDI messages that
        # the Arduino sent while this GUI was being built (initial drawbars,
        # vibrato/chorus...), and that replay calls update_*_display() and
        # emits the signals above. Calling it earlier hits attributes not yet
        # defined (AttributeError) and emits signals that are not connected
        # yet (silently lost).
        controller.set_gui(self)

        logger.info("PySide6 GUI created", extra={"class_name": self.__class__.__name__})

    def _show_shutdown_sequence(self) -> None:
        """
        On shutdown, sequentially displays two images: *Shutting down* and *Bye*
        """
        overlay = QLabel(self)
        overlay.setGeometry(self.rect())
        overlay.setStyleSheet(f"background-color: {PAL.ANTHRACITE_DARK.name()};")
        overlay.setPixmap(QPixmap(os.path.join(BASE_DIR, "images", "shutting_down.png")))
        overlay.setScaledContents(True)
        overlay.show()
        overlay.raise_()
        self._shutdown_overlay = overlay
        QTimer.singleShot(3000, self._show_bye_image)

    def _show_bye_image(self) -> None:
        self._shutdown_overlay.setPixmap(QPixmap(os.path.join(BASE_DIR, "images", "bye.png")))
        QTimer.singleShot(3000, self.shutdown_sequence_done.set)

    def _apply_vintage_style(self) -> None:
        # Plus de regles QTabBar/QTabWidget::pane -- onglets remplaces par
        # le swipe (voir docstring de la classe). QLabel inchange.
        self.setStyleSheet(f"""
            QLabel {{ color: {PAL.CREAM.name()}; background: transparent; }}
        """)

    def _build_registrations_tab(self) -> None:
        outer = QVBoxLayout(self.registrations_tab)
        outer.setContentsMargins(sc(20), sc(16), sc(20), sc(16))
        outer.setSpacing(sc(8))

        section_label_font = vintage_font(sc(20), tracking=110)

        upper_grid = self._build_keyboard_grid(
            "Upper Presets", keyboard="upper", settings=ctl.UPPER_DRAWBARS_SETTINGS,
            bank_b_sub_label="Perc.",
        )
        outer.addLayout(upper_grid)

        outer.addSpacing(sc(48))  # breathing room between the Upper and Lower sections

        lower_grid = self._build_keyboard_grid(
            "Lower Presets", keyboard="lower", settings=ctl.LOWER_DRAWBARS_SETTINGS,
        )
        outer.addLayout(lower_grid)

        # Reserved empty space (VU meters removed here per request) --
        # kept free for something to be added later.
        outer.addStretch(1)

        # The Volume/Reverb/Overdrive frame's height is fully determined by
        # its content (label + spacing + knob + top/bottom margins); compute
        # it up front so the Vibrato/Chorus square frame -- and the selector
        # inside it -- can be sized to match its top/bottom edges exactly.
        vc_padding = sc(8)
        selector_side = sc(240)
        square_frame_side = selector_side + 2 * vc_padding
        vro_content_height = sc(30) + sc(8) + sc(128)  # label + spacing + knob
        vro_padding_v = round((square_frame_side - vro_content_height) / 2)
        vro_frame_height = vro_content_height + vro_padding_v * 2

        self.volume_progress = RotaryKnob()
        self.reverb_progress = RotaryKnob()
        self.overdrive_progress = RotaryKnob()
        self.vibrato_chorus_display = VibratoChorusSelector(side=selector_side)

        self.volume_progress.set(ctl.get_progress_from_volume(self.controller.volume_value))
        self.reverb_progress.set(self.controller.reverb_value / ctl.REVERB_MAX)
        self.overdrive_progress.set(self.controller.overdrive_value / ctl.OVERDRIVE_MAX)

        # Glisser sur ces 3 boutons pilote directement Volume/Reverb/
        # Overdrive -- remplace les 3 encodeurs rotatifs physiques
        # correspondants, retires (voir decisions.md et knobs.RotaryKnob).
        # mixer.setvolume()/l'envoi MIDI CC sont des appels rapides, pas de
        # thread separe necessaire ici (contrairement a Reset/Shutdown plus
        # bas, qui font des appels bloquants).
        self.volume_progress.valueChanged.connect(self.controller.on_volume_knob_changed)
        self.reverb_progress.valueChanged.connect(self.controller.on_reverb_knob_changed)
        self.overdrive_progress.valueChanged.connect(self.controller.on_overdrive_knob_changed)

        def _labelled_column(name: str, widget: QWidget) -> QVBoxLayout:
            col = QVBoxLayout()
            col.setSpacing(sc(8))
            lbl = QLabel(name)
            lbl.setFont(section_label_font)
            lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
            lbl.setFixedHeight(sc(30))  # identical height for every column -> same baseline
            col.addWidget(lbl, alignment=Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignTop)
            col.addWidget(widget, alignment=Qt.AlignmentFlag.AlignHCenter | Qt.AlignmentFlag.AlignTop)
            return col

        bottom_row = QHBoxLayout()
        bottom_row.setAlignment(Qt.AlignmentFlag.AlignTop)

        # Volume/Reverb/Overdrive share one ivory rounded frame -- the same
        # grouping cue as the three physical knobs on the real instrument.
        vro_frame = RoundedIvoryFrame()
        vro_layout = QHBoxLayout(vro_frame)
        vro_layout.setContentsMargins(sc(18), vro_padding_v, sc(18), vro_padding_v)
        vro_layout.setSpacing(sc(40))
        for name, widget in [
            ("Volume", self.volume_progress),
            ("Reverb", self.reverb_progress),
            ("Overdrive", self.overdrive_progress),
        ]:
            vro_layout.addLayout(_labelled_column(name, widget))

        # New grouped drawbar readouts (Upper above, Lower below), filling
        # the gap between Overdrive and the Vibrato/Chorus selector.
        self.upper_drawbars_group = DrawbarGroupReadout("Upper")
        self.lower_drawbars_group = DrawbarGroupReadout("Lower")
        self.upper_drawbars_group.set_text(self.controller.get_upper_dbars_value())
        self.lower_drawbars_group.set_text(self.controller.get_lower_dbars_value())
        drawbars_frame = RoundedIvoryFrame()
        drawbars_frame.setFixedHeight(vro_frame_height)  # match VRO/VC frame heights exactly
        middle_col = QVBoxLayout(drawbars_frame)
        middle_col.setContentsMargins(sc(16), sc(12), sc(16), sc(12))
        middle_col.setSpacing(sc(16))
        middle_col.addStretch(1)
        middle_col.addWidget(self.upper_drawbars_group, alignment=Qt.AlignmentFlag.AlignCenter)
        middle_col.addWidget(self.lower_drawbars_group, alignment=Qt.AlignmentFlag.AlignCenter)
        middle_col.addStretch(1)

        # Vibrato/Chorus gets its own square ivory frame, top/bottom-aligned
        # with the Volume/Reverb/Overdrive frame.
        vc_frame = RoundedIvoryFrame()
        vc_frame.setFixedSize(vro_frame_height, vro_frame_height)
        vc_frame_layout = QVBoxLayout(vc_frame)
        vc_frame_layout.setContentsMargins(vc_padding, vc_padding, vc_padding, vc_padding)
        vc_frame_layout.addWidget(self.vibrato_chorus_display, alignment=Qt.AlignmentFlag.AlignCenter)

        bottom_row.addWidget(vro_frame, alignment=Qt.AlignmentFlag.AlignTop)
        bottom_row.addStretch(1)
        bottom_row.addWidget(drawbars_frame, alignment=Qt.AlignmentFlag.AlignTop)
        bottom_row.addStretch(1)
        bottom_row.addWidget(vc_frame, alignment=Qt.AlignmentFlag.AlignTop)
        outer.addLayout(bottom_row)

    def _build_keyboard_grid(
        self, title: str, keyboard: str, settings: list[str], bank_b_sub_label: str = "",
    ) -> QGridLayout:
        """
        Builds one keyboard's title + 6 preset buttons + A/B live-bank pair,
        all in a single QGridLayout so the title's flanking rules and the
        preset-button row are guaranteed to share the exact same column
        widths -- the title (spanning columns 0-5) lines up pixel-for-pixel
        with the 6 preset buttons below it, and stops right where the A/B
        pair (columns 7-8, separated by a fixed-width spacer column 6)
        begins, since those two buttons serve a different function.
        """
        grid = QGridLayout()
        grid.setHorizontalSpacing(sc(8))
        grid.setVerticalSpacing(sc(10))
        for col in range(6):
            grid.setColumnStretch(col, 1)
        grid.setColumnMinimumWidth(6, sc(22))
        grid.setColumnStretch(6, 0)
        grid.setColumnStretch(7, 1)
        grid.setColumnStretch(8, 1)

        grid.addWidget(PlateTitle(title), 0, 0, 1, 6)

        # "Middle C = Cx": above the A/B pair (columns 7-8), on the same row
        # as the section title.
        middle_c_label = QLabel()
        middle_c_label.setFont(vintage_font(sc(16), tracking=105))
        middle_c_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        grid.addWidget(middle_c_label, 0, 7, 1, 2)
        if keyboard == "upper":
            self.upper_middle_c_label = middle_c_label
            self._set_middle_c_text("upper", self.controller.get_upper_dbars_value())
        else:
            self.lower_middle_c_label = middle_c_label
            self._set_middle_c_text("lower", self.controller.get_lower_dbars_value())

        # 6 preset buttons with fixed drawbars settings
        buttons: list[QPushButton] = []
        for col, preset in enumerate(settings):
            btn = DrawbarPresetButton(preset)
            btn.clicked.connect(functools.partial(self._on_preset_selected, keyboard, col))
            grid.addWidget(btn, 1, col)
            buttons.append(btn)

        # A and B live-bank buttons
        btn_a = BankSelectButton("A")
        btn_b = BankSelectButton("B", bank_b_sub_label)
        btn_a.set_active(True)
        btn_a.clicked.connect(functools.partial(self._on_preset_selected, keyboard, "A"))
        btn_b.clicked.connect(functools.partial(self._on_preset_selected, keyboard, "B"))
        grid.addWidget(btn_a, 1, 7)
        grid.addWidget(btn_b, 1, 8)
        buttons += [btn_a, btn_b]

        if keyboard == "upper":
            self.upper_buttons = buttons
            self.ua, self.ub = btn_a, btn_b
        else:
            self.lower_buttons = buttons
            self.la, self.lb = btn_a, btn_b

        return grid

    def _set_middle_c_text(self, keyboard: str, drawbars_values: str) -> None:
        """Refreshes the "Middle C = Cx" label of one keyboard from its
        9-char drawbars string ("C?" while the positions are still unknown)."""
        position = ctl.get_middle_c_position(drawbars_values) or "C?"
        label = self.upper_middle_c_label if keyboard == "upper" else self.lower_middle_c_label
        label.setText(f"Middle C = {position}")

    def _preset_button_lookup(self, keyboard: str, index) -> Optional[QPushButton]:
        buttons = self.upper_buttons if keyboard == "upper" else self.lower_buttons
        if isinstance(index, int):
            return buttons[index] if index < 6 else None
        if keyboard == "upper":
            return self.ua if index == "A" else self.ub
        return self.la if index == "A" else self.lb

    _PRESET_CMD: dict[tuple, str] = {
        ("upper", 0): "U0", ("upper", 1): "U1", ("upper", 2): "U2",
        ("upper", 3): "U3", ("upper", 4): "U4", ("upper", 5): "U5",
        ("upper", "A"): "UA", ("upper", "B"): "UB",
        ("lower", 0): "L0", ("lower", 1): "L1", ("lower", 2): "L2",
        ("lower", 3): "L3", ("lower", 4): "L4", ("lower", 5): "L5",
        ("lower", "A"): "LA", ("lower", "B"): "LB",
    }

    def _on_preset_selected(self, keyboard: str, index) -> None:
        """
        One of the 6 fixed drawbars presets or live-bank A/B buttons has been pressed.
        """
        cmd = self._PRESET_CMD.get((keyboard, index))
        logger.info("_on_preset_selected: keyboard=%s index=%s cmd=%s", keyboard, index, cmd)

        if cmd is None:
            logger.error("Unknown preset: keyboard=%s index=%s", keyboard, index)
            return

        ctl.send_arduino_cmd(cmd)

        if keyboard == "upper":
            self.unselect_all_upper_presets()
        else:
            self.unselect_all_lower_presets()

        btn = self._preset_button_lookup(keyboard, index)
        if btn is not None and hasattr(btn, "set_active"):
            btn.set_active(True)

        if index in ("A", "B"):
            if keyboard == "upper":
                self._upper_group_active = index
                self.update_upper_drawbars_display(self.controller.get_upper_dbars_value())
            else:
                self._lower_group_active = index
                self.update_lower_drawbars_display(self.controller.get_lower_dbars_value())

    def _build_system_tab(self) -> None:
        outer = QVBoxLayout(self.system_tab)
        outer.setContentsMargins(sc(20), sc(16), sc(20), sc(16))
        outer.setSpacing(sc(16))

        grid, midi_panel, process_panel, stats_panel, volume_panel = \
            build_system_status_grid(ctl.get_rpi_ip_address())
        outer.addLayout(grid)

        outer.addStretch(1)
        outer.addLayout(self._build_reset_shutdown_row())

        self.midi_message_received.connect(midi_panel.add_message)

        # Rafraichissement periodique (process/CPU/temperature/volume) --
        # le journal MIDI, lui, est evenementiel (voir midi_message_received
        # ci-dessus), pas concerne par ce minuteur. Reference conservee sur
        # self pour eviter que Python ne le recupere (garbage collection).
        def _refresh_periodic() -> None:
            process_panel.refresh()
            stats_panel.refresh()
            volume_panel.refresh()

        _refresh_periodic()  # premiere valeur immediate, pas d'attente du premier tick
        self._system_refresh_timer = QTimer(self)
        self._system_refresh_timer.timeout.connect(_refresh_periodic)
        self._system_refresh_timer.start(3000)

    def _build_reset_shutdown_row(self) -> QHBoxLayout:
        """RESET et SHUT DOWN -- remplacent le bouton-poussoir physique sur
        l'axe de l'encodeur Overdrive (appui court/long, retire, voir
        decisions.md). RESET reste un simple tap (comme l'appui court
        d'origine, qui ne demandait aucune confirmation) ; SHUT DOWN exige
        une boite de dialogue de confirmation (voir decision utilisateur --
        un tap accidentel sur un ecran tactile est plus facile qu'un appui
        maintenu ~2s sur un bouton physique)."""
        row = QHBoxLayout()
        row.addStretch(1)

        button_style = f"""
            QPushButton {{
                color: {PAL.CREAM.name()};
                background-color: {PAL.ANTHRACITE_MID.name()};
                border: 1.6px solid {PAL.CREAM.name()};
                border-radius: {sc(10)}px;
                padding: {sc(10)}px {sc(28)}px;
            }}
            QPushButton:pressed {{ background-color: {PAL.ANTHRACITE_DARK.name()}; }}
        """
        reset_btn = QPushButton("RESET")
        reset_btn.setFont(vintage_font(sc(15), tracking=110))
        reset_btn.setStyleSheet(button_style)
        reset_btn.clicked.connect(self._on_reset_clicked)

        shutdown_btn = QPushButton("SHUT DOWN")
        shutdown_btn.setFont(vintage_font(sc(15), tracking=110))
        shutdown_btn.setStyleSheet(button_style)
        shutdown_btn.clicked.connect(self._on_shutdown_clicked)

        row.addWidget(reset_btn)
        row.addSpacing(sc(24))
        row.addWidget(shutdown_btn)
        row.addStretch(1)
        return row

    def _on_reset_clicked(self) -> None:
        # reset_organ() fait des appels bloquants (serie vers l'Arduino,
        # attente de handshake) -- lance sur un thread separe pour ne pas
        # geler l'interface, meme principe que l'ancien bouton physique qui
        # tournait deja sur le thread de callback gpiozero, jamais le
        # thread GUI.
        threading.Thread(target=self.controller.reset_organ, daemon=True).start()

    def _on_shutdown_clicked(self) -> None:
        confirm = QMessageBox(self)
        confirm.setWindowTitle("Shut down")
        confirm.setText("Eteindre l'orgue ?")
        confirm.setIcon(QMessageBox.Icon.Warning)
        confirm.setStandardButtons(QMessageBox.StandardButton.Cancel | QMessageBox.StandardButton.Yes)
        confirm.setDefaultButton(QMessageBox.StandardButton.Cancel)
        if confirm.exec() != QMessageBox.StandardButton.Yes:
            return
        # shutdown_organ() bloque plus longtemps encore que reset_organ()
        # (sequence d'affichage + subprocess shutdown) -- meme raison,
        # thread separe obligatoire pour eviter de geler l'interface (et un
        # deadlock si appele depuis le thread GUI, voir docstring de
        # shutdown_organ : elle attend elle-meme un signal que SEUL le
        # thread GUI peut emettre).
        threading.Thread(target=self.controller.shutdown_organ, daemon=True).start()

    def update_vibrato_chorus_display(self, value: int) -> None:
        """Thread-safe: may be called from the MIDI thread."""
        logger.info(
            "VC value: %d", value,
            extra={"class_name": self.__class__.__name__},
        )
        if ctl.is_vibrato_chorus_value(value):
               self.vibrato_chorus_changed.emit(ctl.VIBRATO_CHORUS_NAMES[value])
        else:
            raise ValueError(
                f"value={value} is not a valid Vibrato/Chorus value."
            )

    def _apply_vibrato_chorus_display(self, name: str) -> None:
        """GUI-thread slot: moves the Vibrato/Chorus selector."""
        self.vibrato_chorus_display.set_selection(name)

    def update_upper_drawbars_display(self, drawbars_values: str) -> None:
        """Thread-safe: may be called from the MIDI thread."""
        logger.info("update_upper_drawbars_display: %s %s %s", drawbars_values, self._upper_group_active, self._percussion_active)
        self.drawbars_display_changed.emit("upper", drawbars_values)

    def update_lower_drawbars_display(self, drawbars_values: str) -> None:
        """Thread-safe: may be called from the MIDI thread."""
        self.drawbars_display_changed.emit("lower", drawbars_values)

    def _apply_drawbars_display(self, keyboard: str, drawbars_values: str) -> None:
        """GUI-thread slot: refreshes one keyboard's 7-segment readout and
        its "Middle C = Cx" label."""
        if keyboard == "upper":
            text = drawbars_values
            if self._upper_group_active == "B" and self._percussion_active:
                # Real B3 behaviour: Percussion disables the rightmost (1')
                # drawbar's circuit on the Upper-B bank.
                text = text[:8] + "-"
            self.upper_drawbars_group.set_text(text)
        else:
            self.lower_drawbars_group.set_text(drawbars_values)
        self._set_middle_c_text(keyboard, drawbars_values)

    def set_percussion_active(self, active: bool) -> None:
        """
        Call this whenever the physical Percussion switch's state for the
        Upper-B drawbar bank becomes available to the software (it isn't
        currently -- the controller has no signal for it, since Percussion
        is wired directly as a physical switch on the console). When True,
        the last drawbar digit is shown as '-', matching the real B3's
        behaviour of disabling that drawbar's circuit while Percussion is
        engaged on Upper B.
        """
        logger.info("set_percussion_active: %s", active)
        self._percussion_active = active
        self.update_upper_drawbars_display(self.controller.get_upper_dbars_value())

    def unselect_all_upper_presets(self) -> None:
        for btn in self.upper_buttons:
            if hasattr(btn, "set_active"):
                btn.set_active(False)

    def unselect_all_lower_presets(self) -> None:
        for btn in self.lower_buttons:
            if hasattr(btn, "set_active"):
                btn.set_active(False)

    def reset_bank_selection(self) -> None:
        """
        Restores the A/B live-bank buttons to their post-creation state --
        Upper A and Lower A both active -- both visually and in the internal
        active-bank tracking (``_upper_group_active`` / ``_lower_group_active``,
        used e.g. by the Percussion masking on Upper B). Call this after a
        successful Arduino reset, since the firmware always comes back up
        with bank A live on both manuals.
        """
        self.unselect_all_upper_presets()
        self.ua.set_active(True)
        self._upper_group_active = "A"

        self.unselect_all_lower_presets()
        self.la.set_active(True)
        self._lower_group_active = "A"

    def destroy(self, destroyWindow: bool = True, destroySubWindows: bool = True) -> None:  # noqa: A003, N803
        """
        Overridden (not the native Qt ``QWidget.destroy`` behaviour) so the
        controller's existing ``self.gui.destroy()`` shutdown call still
        works unchanged: it quits the Qt application instead. Keeps the
        base class's exact parameter names/defaults (unused here) purely so
        this override's signature stays compatible with QWidget.destroy().
        """
        appli = QApplication.instance()
        if appli is not None:
            appli.quit()
