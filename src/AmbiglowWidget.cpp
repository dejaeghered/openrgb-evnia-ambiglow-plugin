/*---------------------------------------------------------*\
| AmbiglowWidget.cpp                                        |
|                                                           |
|   Plugin tab for configuring Evnia Ambiglow monitors      |
|                                                           |
|   SPDX-License-Identifier: GPL-2.0-or-later               |
\*---------------------------------------------------------*/

#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QVBoxLayout>
#include "AmbiglowManager.h"
#include "AmbiglowWidget.h"

enum
{
    COL_NAME,
    COL_MODEL,
    COL_ENABLED,
    COL_ORDER,
    COL_LEDS,
    COL_SERIAL,
    COL_STATUS,
    COL_IDENTIFY,
    COL_COUNT
};

static const char* color_orders[] = { "RGB", "RBG", "GRB", "GBR", "BRG", "BGR" };

static QTableWidgetItem* MakeCheckItem(bool checked)
{
    QTableWidgetItem* item = new QTableWidgetItem();
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    return(item);
}

static QTableWidgetItem* MakeTextItem(const QString& text)
{
    QTableWidgetItem* item = new QTableWidgetItem(text);
    item->setFlags(Qt::ItemIsEnabled);
    return(item);
}

AmbiglowWidget::AmbiglowWidget(AmbiglowManager* manager_ptr, QWidget* parent) : QWidget(parent)
{
    manager  = manager_ptr;
    updating = false;

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* intro = new QLabel(tr("Philips Evnia monitors with Ambiglow. The monitor's USB upstream cable must be connected to this PC "
                                  "(DisplayPort or HDMI alone is not enough). Each enabled monitor appears in the Devices tab; "
                                  "OpenRGB takes over its LEDs once it sends colors. Untick OpenRGB control to give the LEDs back to the "
                                  "monitor's own Ambiglow mode; the device stays in OpenRGB, so effects keep their setup."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    status_label = new QLabel();
    status_label->setWordWrap(true);
    layout->addWidget(status_label);

    QHBoxLayout* controls = new QHBoxLayout();

    QPushButton* rescan = new QPushButton(tr("Rescan"));
    connect(rescan, &QPushButton::clicked, this, [this]() { manager->Rescan(); });
    controls->addWidget(rescan);

    controls->addWidget(new QLabel(tr("Max updates per second:")));
    fps_spin = new QSpinBox();
    fps_spin->setRange(1, 120);
    fps_spin->setToolTip(tr("Upper limit on color updates per monitor (default 60). A frame takes about 3 ms over USB."));
    connect(fps_spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value)
    {
        if(!updating)
        {
            manager->SetMaxFps((unsigned int)value);
        }
    });
    controls->addWidget(fps_spin);
    controls->addStretch();
    layout->addLayout(controls);

    table = new QTableWidget(0, COL_COUNT);
    table->setHorizontalHeaderLabels({ tr("Name"), tr("Model"), tr("OpenRGB control"), tr("Color order"), tr("LEDs (zones)"),
                                       tr("Serial"), tr("Status"), QString() });
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(false);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    connect(table, &QTableWidget::cellChanged, this, &AmbiglowWidget::OnCellChanged);
    layout->addWidget(table, 1);

    other_label = new QLabel();
    other_label->setWordWrap(true);
    layout->addWidget(other_label);

    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &AmbiglowWidget::Refresh);
    timer->start(1000);

    Refresh();
}

void AmbiglowWidget::Refresh()
{
    AmbiglowManagerStatus status = manager->GetStatus();

    updating = true;

    unsigned int connected = 0;
    for(const AmbiglowDeviceStatus& s : status.devices)
    {
        connected += s.connected ? 1 : 0;
    }

    QString text;
    if(!status.message.empty())
    {
        text = QString::fromStdString(status.message);
    }
    else if(status.devices.empty())
    {
        text = tr("No Evnia monitor found. Check that the monitor's USB upstream (USB-B or USB-C) cable is connected to this PC.");
    }
    else
    {
        text = tr("%1 of %2 monitor(s) connected").arg(connected).arg(status.devices.size());
    }
    status_label->setText(text);

    if(!fps_spin->hasFocus())
    {
        fps_spin->setValue((int)status.max_fps);
    }

    /*-----------------------------------------------------*\
    | Rebuild rows only when the device set changes so that |
    | in-progress name edits are not clobbered              |
    \*-----------------------------------------------------*/
    std::vector<std::string> keys;
    for(const AmbiglowDeviceStatus& s : status.devices)
    {
        keys.push_back(s.key);
    }

    if(keys != row_keys)
    {
        row_keys = keys;
        row_orders.clear();
        table->setRowCount((int)status.devices.size());

        for(int row = 0; row < (int)status.devices.size(); row++)
        {
            const AmbiglowDeviceStatus& s = status.devices[row];

            QTableWidgetItem* name = new QTableWidgetItem(QString::fromStdString(s.config.name));
            name->setToolTip(tr("Leave empty to use the model name"));
            table->setItem(row, COL_NAME,    name);
            table->setItem(row, COL_MODEL,   MakeTextItem(QString::fromStdString(s.model) + (s.verified ? "" : tr(" (untested)"))));
            table->setItem(row, COL_ENABLED, MakeCheckItem(s.config.enabled));

            QString zones;
            for(std::size_t idx = 0; idx < s.zones.size(); idx++)
            {
                zones += (idx ? " + " : "") + QString::number(s.zones[idx]);
            }
            QString leds = QString("%1 (%2)").arg(s.led_count).arg(zones);
            if(!s.zones_from_device)
            {
                leds += tr(", assumed");
            }
            table->setItem(row, COL_LEDS,    MakeTextItem(leds));
            table->setItem(row, COL_SERIAL,  MakeTextItem(QString::fromStdString(s.key)));
            table->setItem(row, COL_STATUS,  MakeTextItem(QString()));

            /*---------------------------------------------*\
            | Color order: model default or an override     |
            \*---------------------------------------------*/
            QComboBox* order = new QComboBox();
            order->addItem(tr("Auto (%1)").arg(QString::fromStdString(s.default_color_order)), QString());
            for(const char* o : color_orders)
            {
                order->addItem(o, QString(o));
            }
            int current = order->findData(QString::fromStdString(s.config.color_order));
            order->setCurrentIndex(current < 0 ? 0 : current);
            order->setToolTip(tr("Byte order of the LEDs. Change it if red, green and blue come out swapped."));
            connect(order, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, row](int)
            {
                if(!updating)
                {
                    PushRowConfig(row);
                }
            });
            table->setCellWidget(row, COL_ORDER, order);
            row_orders.push_back(order);

            QPushButton* identify = new QPushButton(tr("Identify"));
            identify->setToolTip(tr("Light this monitor's Ambiglow white for 3 seconds"));
            std::string key = s.key;
            connect(identify, &QPushButton::clicked, this, [this, key]() { manager->Identify(key); });
            table->setCellWidget(row, COL_IDENTIFY, identify);
        }
    }

    for(int row = 0; row < (int)status.devices.size(); row++)
    {
        const AmbiglowDeviceStatus& s = status.devices[row];

        QString state;
        if(!s.connected)
        {
            state = tr("Not connected");
        }
        else if(!s.config.enabled)
        {
            state = tr("Off, the monitor controls its LEDs");
        }
        else if(!s.captured)
        {
            state = tr("Waiting for colors");
        }
        else
        {
            state = tr("Active (%1 frames").arg(s.frames);
            if(s.recaptures > 0)
            {
                state += tr(", control retaken %1x").arg(s.recaptures);
            }
            state += ")";
        }

        if(!s.error.empty() && s.error != "Disconnected")
        {
            state += " - " + QString::fromStdString(s.error);
        }

        table->item(row, COL_STATUS)->setText(state);
        table->item(row, COL_STATUS)->setToolTip(tr("USB %1").arg(QString::fromStdString(s.port)));
    }

    if(status.other_devices.empty())
    {
        other_label->clear();
    }
    else
    {
        QStringList others;
        for(const std::string& other : status.other_devices)
        {
            others << QString::fromStdString(other);
        }
        other_label->setText(tr("Other ENE USB devices (not used): %1").arg(others.join("; ")));
    }

    updating = false;
}

void AmbiglowWidget::OnCellChanged(int row, int column)
{
    if(updating || row < 0 || row >= (int)row_keys.size())
    {
        return;
    }

    if(column == COL_NAME || column == COL_ENABLED)
    {
        PushRowConfig(row);
    }
}

void AmbiglowWidget::PushRowConfig(int row)
{
    if(row < 0 || row >= (int)row_keys.size() || row >= (int)row_orders.size())
    {
        return;
    }

    AmbiglowConfig config;

    config.name        = table->item(row, COL_NAME)->text().trimmed().toStdString();
    config.enabled     = table->item(row, COL_ENABLED)->checkState() == Qt::Checked;
    config.color_order = row_orders[row]->currentData().toString().toStdString();

    manager->SetDeviceConfig(row_keys[row], config);
}
