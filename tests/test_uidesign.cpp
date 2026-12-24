// The numbers behind .claude/skills/ui-design/SKILL.md: every built-in
// palette keeps its labels readable, and the stylesheet stays on the scale.

#include <QRegularExpression>
#include <QtTest>

#include "theme/metrics.h"
#include "theme/stylesheet.h"
#include "traceview/appearance.h"
#include "traceview/thememanager.h"

using namespace traceview;

namespace {
constexpr double kNormalText = 4.5;
constexpr double kTint = 0.16;

// The value of `property` in the rule that starts with `selector`.
QString ruleValue(const QString& css, const QString& selector, const QString& property) {
    const QRegularExpression rule(QRegularExpression::escape(selector) +
                                  QStringLiteral(R"(\s*\{([^}]*)\})"));
    const QRegularExpression value(QStringLiteral(R"((?:^|[\s;]))") + property +
                                   QStringLiteral(R"(:\s*([^;]+);)"));
    return value.match(rule.match(css).captured(1)).captured(1);
}
}  // namespace

class TestUiDesign : public QObject {
    Q_OBJECT

private slots:
    void readableOnReachesTheMinimum();
    void readableOnKeepsAColorThatAlreadyWorks();
    void palettesAreReadable_data();
    void palettesAreReadable();
    void stylesheetIsComplete_data();
    void stylesheetIsComplete();
};

void TestUiDesign::readableOnReachesTheMinimum() {
    const QColor amber("#B9821F");
    QVERIFY(contrastRatio(amber, Qt::white) < kNormalText);
    QVERIFY(contrastRatio(readableOn(amber, {Qt::white}), Qt::white) >= kNormalText);
    QVERIFY(contrastRatio(readableOn(QColor("#333333"), {Qt::black}), Qt::black) >= kNormalText);
}

void TestUiDesign::readableOnKeepsAColorThatAlreadyWorks() {
    QCOMPARE(readableOn(QColor("#102030"), {Qt::white}), QColor("#102030"));
}

void TestUiDesign::palettesAreReadable_data() {
    QTest::addColumn<ThemePalette>("palette");
    for (const ThemePalette& palette : ThemeManager::instance().availableThemes()) {
        QTest::newRow(qPrintable(palette.id)) << palette;
    }
}

void TestUiDesign::palettesAreReadable() {
    QFETCH(ThemePalette, palette);
    const QString css = buildStyleSheet(palette);
    const struct {
        const char* tone;
        QColor color;
    } tones[] = {{"accent", palette.accent},
                 {"success", palette.success},
                 {"warning", palette.warning},
                 {"danger", palette.danger}};
    for (const auto& [tone, color] : tones) {
        const QString badge = QStringLiteral("QLabel#statusBadge[tone=\"%1\"]").arg(tone);
        const QColor text(ruleValue(css, badge, QStringLiteral("color")));
        QVERIFY2(text.isValid(), tone);
        for (const QColor& base : {palette.background, palette.surface, palette.surfaceAlt}) {
            QVERIFY2(contrastRatio(text, mixColors(color, base, kTint)) >= kNormalText, tone);
        }
        QVERIFY2(contrastRatio(textOnFill(color, palette), color) >= kNormalText, tone);
    }
    for (const char* state : {"hover", "pressed"}) {
        const QString rule = QStringLiteral("QPushButton[variant=\"primary\"]:%1").arg(state);
        const QColor fill(ruleValue(css, rule, QStringLiteral("background-color")));
        QVERIFY2(fill.isValid(), state);
        QVERIFY2(contrastRatio(textOnFill(palette.accent, palette), fill) >= kNormalText, state);
    }
}

void TestUiDesign::stylesheetIsComplete_data() {
    palettesAreReadable_data();
}

void TestUiDesign::stylesheetIsComplete() {
    QFETCH(ThemePalette, palette);
    QString css = buildStyleSheet(palette);
    css.remove(QRegularExpression(QStringLiteral(R"(/\*.*?\*/)"),
                                  QRegularExpression::DotMatchesEverythingOption));
    // A misspelt @token@ silently drops its rule.
    const QRegularExpressionMatch token =
        QRegularExpression(QStringLiteral("@[A-Za-z]+@")).match(css);
    QVERIFY2(!token.hasMatch(), qPrintable(token.captured()));
    QCOMPARE(css.count('{'), css.count('}'));
}

QTEST_MAIN(TestUiDesign)
#include "test_uidesign.moc"
