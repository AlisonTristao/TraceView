#pragma once

#include <QDoubleSpinBox>

namespace traceview {

// Use this for every decimal field in a config editor. Unlike
// QDoubleSpinBox it:
//  - accepts both '.' and ',' as the decimal separator;
//  - steps one decade below the current value (0.1 at 1.x);
//  - commits only on Enter, focus loss or a step, so the undo round trip
//    does not reformat the text mid-typing.
class DoubleSpinBox : public QDoubleSpinBox {
    Q_OBJECT

public:
    explicit DoubleSpinBox(QWidget* parent = nullptr);

    QValidator::State validate(QString& input, int& pos) const override;
    double valueFromText(const QString& text) const override;

private:
    QString normalizedDecimalSeparator(const QString& text) const;
};

}  // namespace traceview
