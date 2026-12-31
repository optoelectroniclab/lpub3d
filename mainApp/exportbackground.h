/****************************************************************************
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.
**
****************************************************************************/

/****************************************************************************
 *
 * Choice of the backgrounds for an export or a printout: as in the document,
 * white page or everything white. The document and the page on screen are not
 * changed. Exporting and printing remember their own choice.
 *
 ***************************************************************************/

#ifndef EXPORTBACKGROUND_H
#define EXPORTBACKGROUND_H

#include <QGroupBox>

class QRadioButton;

namespace ExportBackground
{

enum Choice { AsInDocument, WhitePage, AllWhite };

/* the choice of the last export (or printout) */
Choice saved(bool print);

/* use the choice from now on until reset() and remember it */
void apply(Choice choice, bool print);

/* back to the backgrounds of the document */
void reset();

/* one option for each choice, starts with the saved one */
class Box : public QGroupBox
{
public:
    explicit Box(bool print, QWidget *parent = nullptr);
    Choice choice() const;

private:
    QRadioButton *mWhitePage;
    QRadioButton *mAllWhite;
};

} // namespace ExportBackground

#endif // EXPORTBACKGROUND_H
