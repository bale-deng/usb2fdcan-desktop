#pragma once
#include <QVariant>

class QFrame;
class QLabel;
class QPushButton;
class QVBoxLayout;
class QWidget;

namespace dingcan {

// Small helpers shared by the main window and the motor pages so every screen is built from the
// same cards, captions and control heights.

void repolish(QWidget *w);
void setProp(QWidget *w, const char *name, const QVariant &value);  // sets a style sheet property and repolishes on change
QLabel *makeLabel(const QString &text, const char *role, QWidget *parent = nullptr);
QFrame *makeCard(QVBoxLayout *&layout, QWidget *parent = nullptr);  // rounded surface; layout is its content layout
QWidget *field(const QString &caption, QWidget *control, QLabel **captionOut = nullptr);  // caption above a control
void setButtonKind(QPushButton *b, const char *kind);               // "primary", "danger" or "" for the plain look

int controlHeight(const QWidget *w);                                // one height for buttons, fields and pills
void unifyControlHeights(QWidget *root, int height);                // applies it to every control under root

}  // namespace dingcan
