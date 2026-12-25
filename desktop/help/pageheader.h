#pragma once
#include "uipalette.h"
#include <QtWidgets>
inline void addPageHeader(QVBoxLayout *layout,const QString &name,QLayout *actions=nullptr){
    auto title=new QLabel(name);title->setObjectName("pageTitle");title->setTextFormat(Qt::PlainText);
    title->setStyleSheet(UiPalette::style("font-size:18px;font-weight:600;color:#eeeeee;background:transparent;"));
    title->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);
    const auto accent=name=="Mail"?UiPalette::Mail:name=="Calendar"?UiPalette::Calendar:name=="Note"?UiPalette::Note:name=="Chat"?UiPalette::Chat:UiPalette::Settings;
    auto marks=new QWidget;marks->setFixedSize(4,19);marks->setAttribute(Qt::WA_TransparentForMouseEvents);
    marks->setStyleSheet(QString("background:%1;border-radius:2px;").arg(accent.name()));
    auto heading=new QHBoxLayout;heading->setContentsMargins(0,12,0,12);heading->setSpacing(10);heading->addStrut(37);
    heading->addWidget(marks,0,Qt::AlignVCenter);heading->addWidget(title,0,Qt::AlignVCenter);heading->addStretch();
    if(actions)heading->addLayout(actions);
    layout->addLayout(heading);
}
