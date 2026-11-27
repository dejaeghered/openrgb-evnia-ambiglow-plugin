/*---------------------------------------------------------*\
| AmbiglowWidget.h                                          |
|                                                           |
|   Plugin tab for configuring Evnia Ambiglow monitors      |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#pragma once

#include <QComboBox>
#include <QLabel>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>
#include <string>
#include <vector>

class AmbiglowManager;

class AmbiglowWidget : public QWidget
{
    Q_OBJECT

public:
    explicit AmbiglowWidget(AmbiglowManager* manager, QWidget* parent = nullptr);

private slots:
    void    Refresh();
    void    OnCellChanged(int row, int column);

private:
    AmbiglowManager*            manager;
    QLabel*                     status_label;
    QLabel*                     other_label;
    QSpinBox*                   fps_spin;
    QTableWidget*               table;
    QTimer*                     timer;

    std::vector<std::string>    row_keys;
    std::vector<QComboBox*>     row_orders;
    bool                        updating;

    void    PushRowConfig(int row);
};
