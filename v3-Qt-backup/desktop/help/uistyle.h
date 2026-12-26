#pragma once
#include "uipalette.h"
namespace UiStyle {
inline const QString sheet = UiPalette::style(R"qss(
QWidget { color:#E5EEF2; background:#0D1C27; font-family:"DengXian"; font-size:15px; }
QLabel { background:transparent; }
QDialog { background:#142936; border:1px solid #304B5B; border-radius:8px; }
QLabel[role="title"] { font-size:28px; font-weight:600; color:#E5EEF2; padding:4px 0; }
QLabel[role="muted"] { color:#9FB6C3; font-size:13px; }
QPushButton,QPushButton[role="secondary"] { color:#edf0f5; background:#20252e; border:1px solid #343c4a; border-radius:6px; padding:7px 11px; min-height:20px; font-size:12px; font-weight:500; }
QPushButton:enabled:hover,QPushButton[role="secondary"]:enabled:hover { background:#244858; color:#62ace6; border-color:#62ace6; }
QPushButton:enabled:pressed,QPushButton[role="secondary"]:enabled:pressed { background:#285366; }
QPushButton[role="primary"] { background:#62ace6; color:#10161c; border-color:transparent; font-weight:600; }
QPushButton[role="primary"]:enabled:hover { background:#62ace6; color:#10161c; border-color:#edf0f5; }
QPushButton[role="primary"]:enabled:pressed { background:#285366; color:#edf0f5; }
QPushButton[role="ghost"],QPushButton[role="flat"] { background:transparent; border-color:transparent; color:#9ba3b0; }
QPushButton[role="ghost"]:enabled:hover,QPushButton[role="ghost"]:enabled:pressed,QPushButton[role="flat"]:enabled:hover,QPushButton[role="flat"]:enabled:pressed { background:transparent; border-color:transparent; color:#62ace6; }
QPushButton[role="danger"],QPushButton[danger="true"] { color:#e06c75; }
QPushButton[role="danger"]:enabled:hover,QPushButton[danger="true"]:enabled:hover { background:rgba(224,108,117,36); color:#e06c75; border-color:#e06c75; }
QPushButton[role="danger"]:enabled:pressed,QPushButton[danger="true"]:enabled:pressed { background:rgba(224,108,117,61); color:#e06c75; }
QPushButton:enabled:focus,QPushButton[role="secondary"]:enabled:focus,QPushButton[role="ghost"]:enabled:focus,QPushButton[role="flat"]:enabled:focus,QPushButton[role="danger"]:enabled:focus,QPushButton[danger="true"]:enabled:focus { border-color:#62ace6; }
QPushButton[role="primary"]:enabled:focus { border-color:#edf0f5; }
QPushButton:disabled,QPushButton[role="primary"]:disabled,QPushButton[role="secondary"]:disabled,QPushButton[role="ghost"]:disabled,QPushButton[role="flat"]:disabled,QPushButton[role="danger"]:disabled,QPushButton[danger="true"]:disabled { color:#636c7a; border-color:#262c36; background:#1a1e25; }
QLineEdit,QTextEdit,QPlainTextEdit,QDateTimeEdit,QSpinBox,QComboBox {
 background:#13161b; color:#edf0f5; border:1px solid #343c4a; border-radius:6px; padding:7px 11px; selection-background-color:#285366; selection-color:#edf0f5;
}
QLineEdit:enabled:focus,QTextEdit:enabled:focus,QPlainTextEdit:enabled:focus,QDateTimeEdit:enabled:focus,QSpinBox:enabled:focus,QComboBox:enabled:focus { border-color:#62ace6; }
QLineEdit:disabled,QTextEdit:disabled,QPlainTextEdit:disabled,QDateTimeEdit:disabled,QSpinBox:disabled,QComboBox:disabled { color:#636c7a; border-color:#262c36; background:#13161b; }
QAbstractSpinBox QLineEdit,QAbstractSpinBox QLineEdit:focus,QAbstractSpinBox QLineEdit:disabled { border:0; padding:0; background:transparent; }
QComboBox QAbstractItemView { color:#E5EEF2; background:#1B3645; border:1px solid #80BECE; selection-background-color:#285366; }
QTreeWidget,QListWidget,QTableWidget { background:#0D1C27; border:0; outline:0; alternate-background-color:#142936; }
QTreeWidget::item { padding:5px 8px; border-bottom:1px solid #233E4D; }
QTreeWidget::item:hover,QListWidget::item:hover { background:#1B3645; }
QTreeWidget::item:selected,QListWidget::item:selected { background:#244858; color:#E5EEF2; }
QHeaderView::section { color:#9FB6C3; background:#0D1C27; border:0; padding:9px; border-bottom:1px solid #304B5B; }
QTabBar::tab { color:#9FB6C3; background:transparent; border:0; border-bottom:2px solid transparent; padding:11px 20px; }
QTabBar::tab:selected { color:#E5EEF2; border-bottom:2px solid #80BECE; }
QTabBar::tab:hover { color:#E5EEF2; background:#142936; }
QScrollArea { border:0; }
QScrollBar:vertical { background:transparent; width:7px; margin:0; }
QScrollBar::handle:vertical { background:#304B5B; min-height:28px; border-radius:3px; }
QScrollBar::handle:vertical:hover { background:#80BECE; }
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical { height:0; }
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical { background:transparent; }
QScrollBar:horizontal { background:transparent; height:7px; }
QScrollBar::handle:horizontal { background:#304B5B; min-width:28px; border-radius:3px; }
QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal { width:0; }
QCheckBox { spacing:9px; background:transparent; }
QCheckBox::indicator { width:16px; height:16px; border:1px solid #718C9D; border-radius:3px; background:#142936; }
QCheckBox::indicator:checked { background:#285366; border:2px solid #80BECE; }
QGroupBox { border:1px solid #304B5B; border-radius:7px; margin-top:15px; padding:16px 12px 12px; }
QGroupBox::title { subcontrol-origin:margin; left:12px; padding:0 6px; color:#80BECE; }
QToolTip { background:#1B3645; color:#E5EEF2; border:1px solid #80BECE; padding:6px; }
QMenu { background:#142936; color:#E5EEF2; border:1px solid #304B5B; padding:5px; }
QMenu::item { padding:7px 22px; border-radius:3px; }
QMenu::item:selected { background:#244858; }
QStatusBar { background:#0D1C27; color:#9FB6C3; border-top:1px solid #233E4D; font-size:12px; }
QProgressBar { background:#142936; border:1px solid #304B5B; border-radius:4px; text-align:center; }
QProgressBar::chunk { background:#80BECE; border-radius:3px; }
)qss");
}
