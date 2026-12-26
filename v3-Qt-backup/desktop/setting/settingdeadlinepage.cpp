#include "settingdeadlinepage.h"
#include "settingcontrols.h"
#include "configmanager.h"
#include "tagrules.h"
#include <QGroupBox>
#include <algorithm>
SettingDeadlinePage::SettingDeadlinePage(QWidget *parent,bool noteScope):QWidget(parent),noteScope(noteScope){
    auto layout=new QVBoxLayout(this);layout->setContentsMargins(0,0,0,0);layout->setSpacing(14);
    if(!noteScope){
        auto fields=new QGroupBox("全局提前提醒");auto form=SettingControls::form(fields);
        advances=new QListWidget;advances->setObjectName("advanceMinutesList");
        advances->setAccessibleName("已设置的提前提醒");
        advances->setViewMode(QListView::IconMode);advances->setWrapping(true);
        advances->setResizeMode(QListView::Adjust);advances->setMovement(QListView::Static);
        advances->setSpacing(5);advances->setFixedHeight(80);
        advances->setStyleSheet("QListWidget::item { border:1px solid #7f465e; border-radius:11px; padding:2px 9px; }");
        form->addRow(advances);
        advance=new NoWheelSpinBox;advance->setObjectName("advanceMinutes");
        advance->setRange(1,10080);advance->setValue(15);advance->setSuffix(" 分钟");
        advance->setAccessibleName("添加提前提醒的分钟数");
        addAdvance=new SettingButton("添加");removeAdvance=new SettingButton("移除选中项");
        addAdvance->setObjectName("addAdvance");
        removeAdvance->setObjectName("removeAdvance");
        auto buttons=new QHBoxLayout;buttons->addWidget(advance);
        buttons->addWidget(addAdvance);buttons->addWidget(removeAdvance);buttons->addStretch();
        form->addRow(buttons);layout->addWidget(fields);
        auto updateActions=[this]{
            addAdvance->setEnabled(!ConfigManager::getInstance()->getDeadlineBasical().advanceMinutesList.contains(advance->value()));
            removeAdvance->setEnabled(advances->currentItem()!=nullptr);
        };
        connect(advance,&QSpinBox::valueChanged,this,updateActions);
        connect(advances,&QListWidget::currentItemChanged,this,updateActions);
        connect(addAdvance,&QPushButton::clicked,this,[this]{
            auto *manager=ConfigManager::getInstance();auto config=manager->getDeadlineBasical();
            if(config.advanceMinutesList.contains(advance->value()))return;
            config.advanceMinutesList.append(advance->value());
            std::sort(config.advanceMinutesList.begin(),config.advanceMinutesList.end(),std::greater<int>());
            manager->setDeadlineBasical(config);
        });
        connect(removeAdvance,&QPushButton::clicked,this,[this]{
            const auto *selected=advances->currentItem();if(!selected)return;
            auto *manager=ConfigManager::getInstance();auto config=manager->getDeadlineBasical();
            config.advanceMinutesList.removeAll(selected->data(Qt::UserRole).toInt());
            manager->setDeadlineBasical(config);
        });
    }
    layout->addWidget(SettingControls::label(noteScope?"Note 常用标签":"Calendar 常用标签"));
    tags=new SettingsListWidget;tags->setObjectName(noteScope?"noteTags":"commonTags");SettingControls::configureList(tags);
    tags->setViewMode(QListView::IconMode);tags->setFlow(QListView::LeftToRight);tags->setWrapping(true);tags->setResizeMode(QListView::Adjust);tags->setMovement(QListView::Snap);tags->setSpacing(6);
    tags->setStyleSheet(noteScope
        ? "QListWidget#noteTags { background: transparent; border: 0; } QListWidget#noteTags::item { color: #92c47b; background: rgba(146,196,123,36); border: 1px solid rgba(146,196,123,107); border-radius: 12px; padding: 2px 9px; } QListWidget#noteTags::item:selected { background: #92c47b; color: #10161c; } QListWidget#noteTags::item:hover:!selected { background: rgba(146,196,123,60); }"
        : "QListWidget#commonTags { background: transparent; border: 0; } QListWidget#commonTags::item { color: #dc87aa; background: rgba(220,135,170,36); border: 1px solid rgba(220,135,170,107); border-radius: 12px; padding: 2px 9px; } QListWidget#commonTags::item:selected { background: #dc87aa; color: #10161c; } QListWidget#commonTags::item:hover:!selected { background: rgba(220,135,170,60); }");
    tags->setDragDropMode(QAbstractItemView::InternalMove);tags->setDefaultDropAction(Qt::MoveAction);layout->addWidget(tags);
    auto controls=new QHBoxLayout;
    for(const auto &name:{"修改","删除","上移","下移","添加"}){
        auto button=new SettingButton(name);button->setObjectName("tag"+QString(name));controls->addWidget(SettingControls::buttonSlot(button,true));
        connect(button,&QPushButton::clicked,this,[this,name]{
            const auto action=QString(name);if(action=="添加"||action=="修改"){editTag(action=="添加");return;}
            const int row=tags->currentRow();auto values=this->values();if(row<0||row>=values.size())return;int target=row;
            if(action=="删除")values.removeAt(row);else{target=row+(action=="上移"?-1:1);if(target<0||target>=values.size())return;values.swapItemsAt(row,target);}
            applyValues(values);tags->setCurrentRow(qMin(target,tags->count()-1));
        });
    }
    layout->addLayout(controls);
    connect(tags->model(),&QAbstractItemModel::rowsMoved,this,[this]{
        QStringList values;for(int i=0;i<tags->count();++i)values.append(tags->item(i)->text());
        // Do not reset the model inside its own rowsMoved notification.
        QTimer::singleShot(0,this,[this,values]{applyValues(values);});
    });
    connect(ConfigManager::getInstance(),noteScope?&ConfigManager::noteTagsChanged:&ConfigManager::deadlineChanged,this,&SettingDeadlinePage::resetUI);resetUI();
}
void SettingDeadlinePage::resetUI(){
    if(advances){
        auto minutes=ConfigManager::getInstance()->getDeadlineBasical().advanceMinutesList;
        std::sort(minutes.begin(),minutes.end(),std::greater<int>());
        const QSignalBlocker blocker(advances);
        const int selected=advances->currentItem()?advances->currentItem()->data(Qt::UserRole).toInt():0;
        advances->clear();
        for(int value:minutes){
            auto item=new QListWidgetItem(QString("%1 分钟").arg(value),advances);
            item->setData(Qt::UserRole,value);
            if(value==selected)advances->setCurrentItem(item);
        }
        addAdvance->setEnabled(!minutes.contains(advance->value()));
        removeAdvance->setEnabled(advances->currentItem()!=nullptr);
    }
    const QSignalBlocker blocker(tags);
    const auto selected=tags->currentItem()?tags->currentItem()->text():QString();tags->clear();tags->addItems(values());
    const auto found=tags->findItems(selected,Qt::MatchExactly);if(!found.isEmpty())tags->setCurrentItem(found.first());
}
void SettingDeadlinePage::editTag(bool creating){
    if(!creating&&!tags->currentItem())return;const auto original=creating?QString():tags->currentItem()->text();
    const auto draftKey=creating?QString("new"):original;
    for(auto draft:findChildren<QDialog*>("tagPopup",Qt::FindDirectChildrenOnly))if(draft->property("draftKey").toString()==draftKey){SettingControls::showPopup(draft,tags);return;}
    auto popup=SettingControls::popup(this,creating?"添加标签":"修改标签","tagPopup");popup->setProperty("draftKey",draftKey);auto layout=qobject_cast<QVBoxLayout*>(popup->layout());
    auto input=new QLineEdit(original);input->setObjectName("tagInput");input->setMaxLength(64);input->setPlaceholderText("最多 10，中文计 2，英文计 1");layout->addWidget(input);
    auto error=new QLabel;layout->addWidget(error);auto save=new SettingButton(creating?"添加":"应用");save->setObjectName("tagApply");layout->addWidget(SettingControls::buttonSlot(save));
    auto apply=[=]{
        const auto text=input->text().trimmed();auto values=this->values();
        const auto reason=TagRules::error(input->text());if(!reason.isEmpty()){error->setText(reason);return;}
        if(values.contains(text)&&(creating||text!=original)){error->setText("此标签已存在");return;}
        if(creating)values.append(text);else {const int index=values.indexOf(original);if(index<0){error->setText("原标签已被移除");return;}values[index]=text;}
        applyValues(values);const auto added=tags->findItems(text,Qt::MatchExactly);if(!added.isEmpty())tags->setCurrentItem(added.first());popup->close();
    };
    connect(save,&QPushButton::clicked,popup,apply);connect(input,&QLineEdit::returnPressed,popup,apply);
    popup->setMinimumWidth(360);SettingControls::showPopup(popup,tags);input->setFocus();input->selectAll();
}

QStringList SettingDeadlinePage::values() const {return noteScope?ConfigManager::getInstance()->noteTags():ConfigManager::getInstance()->commonTags();}
void SettingDeadlinePage::applyValues(const QStringList &values){if(noteScope)ConfigManager::getInstance()->setNoteTags(values);else ConfigManager::getInstance()->setCommonTags(values);}
