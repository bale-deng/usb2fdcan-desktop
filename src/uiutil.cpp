#include "uiutil.h"

#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace dingcan {

void repolish(QWidget *w) {
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}

void setProp(QWidget *w, const char *name, const QVariant &value) {
    if (w->property(name) == value)
        return;
    w->setProperty(name, value);
    repolish(w);
}

QLabel *makeLabel(const QString &text, const char *role, QWidget *parent) {
    auto *l = new QLabel(text, parent);
    l->setProperty("role", role);
    if (QByteArray(role) == "pill")
        l->setAlignment(Qt::AlignCenter);
    return l;
}

QFrame *makeCard(QVBoxLayout *&layout, QWidget *parent) {
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("card"));
    layout = new QVBoxLayout(card);
    const int em = card->fontMetrics().height();
    layout->setContentsMargins(em, em * 3 / 4, em, em);
    layout->setSpacing(em * 3 / 4);
    return card;
}

QWidget *field(const QString &caption, QWidget *control, QLabel **captionOut) {
    auto *w = new QWidget;
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(w->fontMetrics().height() / 5);
    auto *c = makeLabel(caption, "muted", w);
    c->setFixedHeight(w->fontMetrics().height());
    l->addWidget(c);
    l->addWidget(control);
    if (captionOut)
        *captionOut = c;
    return w;
}

void setButtonKind(QPushButton *b, const char *kind) { setProp(b, "kind", kind); }

int controlHeight(const QWidget *w) { return w->fontMetrics().height() * 9 / 5 + 2; }

void unifyControlHeights(QWidget *root, int height) {
    for (QWidget *w : root->findChildren<QWidget *>()) {
        if (qobject_cast<QPushButton *>(w) || qobject_cast<QToolButton *>(w) || qobject_cast<QComboBox *>(w) ||
            qobject_cast<QAbstractSpinBox *>(w)) {
            w->setFixedHeight(height);
        } else if (auto *e = qobject_cast<QLineEdit *>(w)) {
            // The editor inside a combo box or spin box is sized by its parent.
            if (!qobject_cast<QComboBox *>(e->parentWidget()) && !qobject_cast<QAbstractSpinBox *>(e->parentWidget()))
                e->setFixedHeight(height);
        } else if (auto *l = qobject_cast<QLabel *>(w); l && l->property("role").toString() == QLatin1String("pill")) {
            l->setFixedHeight(l->property("compact").toBool() ? height * 4 / 5 : height);
        }
    }
}

}  // namespace dingcan
