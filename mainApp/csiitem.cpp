 
/****************************************************************************
**
** Copyright (C) 2007-2009 Kevin Clague. All rights reserved.
** Copyright (C) 2015 - 2025 Trevor SANDY. All rights reserved.
**
** This file may be used under the terms of the GNU General Public
** License version 2.0 as published by the Free Software Foundation
** and appearing in the file LICENSE.GPL included in the packaging of
** this file.  Please review the following information to ensure GNU
** General Public Licensing requirements will be met:
** http://www.trolltech.com/products/qt/opensource.html
**
** This file is provided AS IS with NO WARRANTY OF ANY KIND, INCLUDING THE
** WARRANTY OF DESIGN, MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
**
****************************************************************************/

/****************************************************************************
 *
 * The class described in this file is the graphical representation of
 * a step's construction step image (CSI), or assembly image.
 *
 * Please see lpub.h for an overall description of how the files in LPub3D
 * make up the LPub3D program.
 *
 ***************************************************************************/
#include <QMenu>
#include <QPointer>
#include <QAction>
#include <QGraphicsRectItem>
#include <QGraphicsSceneContextMenuEvent>

#include "lpub.h"
#include "step.h"
#include "ranges.h"
#include "ranges_element.h"
#include "callout.h"
#include "calloutbackgrounditem.h"
#include "csiitem.h"
#include "detailimage.h"
#include "viewsection.h"
#include "partmarks.h"
#include "csiannotation.h"
#include "dependencies.h"
#include "metaitem.h"
#include "commonmenus.h"
#include "pointer.h"
#include "paths.h"
#include "editwindow.h"
#include "submodelusage.h"
#include "positionlock.h"
#include "pairdialog.h"
#include "ranges_item.h"
#include "stepcamera.h"

#include "lc_viewwidget.h"
#include "lc_previewwidget.h"
#include "camera.h"

#include <QApplication>
#include <QGraphicsView>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTimer>
#include <cmath>

CsiItem::CsiItem(
  Step          *_step,
  Meta          *_meta,
  QPixmap       &pixmap,
  int            _submodelLevel,
  QGraphicsItem *parent,
  PlacementType  _parentRelativeType) :
  isHovered(false),
  mouseIsDown(false)
{
    step               = _step;
    meta               = _meta;
    submodelLevel      = _submodelLevel;
    parentRelativeType = _parentRelativeType;
    hiddenAnnotations  = false;

    setPixmap(pixmap);
    setParentItem(parent);

    assem = &meta->LPub.assem;
    // TODO - This might be suspect, consider changing to individual instance per step
    if (step->multiStep) {
      divider = &meta->LPub.multiStep.divider;
    } else if (step->calledOut) {
      divider = &meta->LPub.callout.divider;
    } else {
      divider = nullptr;
    }

    modelScale = meta->LPub.assem.modelScale;

    setTransformationMode(Qt::SmoothTransformation);

    setToolTip(tr("Assembly (%1) [%2 x %3 px] - right-click to modify")
               .arg(step->path())
               .arg(boundingRect().width())
               .arg(boundingRect().height()));

    setFlag(QGraphicsItem::ItemIsSelectable,true);
    setFlag(QGraphicsItem::ItemIsFocusable, true);
    setFlag(QGraphicsItem::ItemIsMovable,true);
    setAcceptHoverEvents(true);
    setData(ObjectId, AssemObj);
    setZValue(ASSEM_ZVALUE_DEFAULT);

    // a section can have large empty areas, but it can be selected everywhere
    if (ViewSection(step->csiStepMeta.viewSection.value()).isValid())
        setShapeMode(QGraphicsPixmapItem::BoundingRectShape);
}

void CsiItem::loadTheViewer(bool override, bool zoomExtents)
{
    bool stepAlreadySet = gui->getViewerStepKey() == step->viewerStepKey && lpub->currentStep;
    if (!stepAlreadySet || override) {
        if (!stepAlreadySet)
            lpub->setCurrentStep(step);
        gui->resetViewerImage(zoomExtents);
        gui->showLine(step->topOfStep());
    } else
        gui->RaiseVisualEditDockWindow();
}

/********************************************
 *
 * partLine
 *
 * this adds a csiPart to the csiParts list
 * and updates the lineType index accordingly
 * taking into account part groups, types and
 * part names meta commands
 *
 ********************************************/

void CsiItem::partLine(
   const QString &partLine,
   QStringList   &csiParts,
   QVector<int>  &typeIndexes,
   int            lineNumber,
   Rc             rc)
{
    // All Visual Editor (LeoCad) metas are written to csiParts
    // for group meta lines, substitute lineNumber with Rc
    int index;
    switch (rc) {
    case FadeRc:
    case SilhouetteRc:
    case TexMapRc:
    case ColourRc:
    case PartNameRc:
    case PartTypeRc:
    case MLCadGroupRc:
    case LDCadGroupRc:
        index = rc;
        break;
    default:
        index = lineNumber;
        break;
    }
    csiParts.append(partLine);
    typeIndexes.append(index);
}

 /*
 * For partLine(), the BuildMod behaviour, when we are processing a buildModLevel, populates
 * the buildModCsiParts list, its corresponding buildModLineTypeIndexes and sets
 * buildModItems (bool) to then number of mod lines.
 * Otherwise, the csiParts list is updatd. If there are buildModItems, buildModCsiParts
 * are added to csiParts and the BuildMod registers (parts, indexes and items flag) are
 * reset. Lastly, csiParts and there repspective lineTypeIndexes are updated.
 */

void CsiItem::partLine(
     const QString      &partLine,
     PartLineAttributes &pla,
     int                 index,
     Rc                  rc)
{
    if (pla.buildModLevel) {
        if (! pla.buildModIgnore) {
            CsiItem::partLine(partLine,pla.buildModCsiParts,pla.buildModLineTypeIndexes,index/*relativeTypeIndx*/,rc);
            pla.buildModItems = pla.buildModCsiParts.size();
        }
    } else {
        if (pla.buildModItems) {
            pla.csiParts        << pla.buildModCsiParts;
            pla.lineTypeIndexes << pla.buildModLineTypeIndexes;
            pla.buildModCsiParts.clear();
            pla.buildModLineTypeIndexes.clear();
            pla.buildModItems = false;
        }
        CsiItem::partLine(partLine,pla.csiParts,pla.lineTypeIndexes,index/*relativeTypeIndx*/,rc);
    }
}

/**************************************/

void CsiItem::placeCsiPartAnnotations()
{
    if (!assem->annotation.display.value() || !step->csiAnnotations.size())
        return;

    QHash<QString, PliPart*> pliParts;

    step->pli.getParts(pliParts);

    if (!pliParts.size())
        return;

    for (int i = 0; i < step->csiAnnotations.size(); ++i) {
        CsiAnnotation *ca = step->csiAnnotations[i];
        if (!hiddenAnnotations)
            hiddenAnnotations = ca->caMeta.icon.value().hidden;
        if (!ca->caMeta.icon.value().hidden) {
            QString key       = QString("%1_%2")
                                        .arg(ca->caMeta.icon.value().typeBaseName)
                                        .arg(ca->caMeta.icon.value().typeColor);
            PliPart *part     = pliParts[key];

            if (!part)
                continue;

            for (int i = 0; i < part->instances.size(); ++i) {
                if (ca->partLine == part->instances[i] && part->text.size()) {
                    CsiAnnotationItem *caItem = new CsiAnnotationItem();
                    caItem->addGraphicsItems(ca,step,part,this,true);
                }
            }
        }
    }
}

void CsiItem::setFlag(GraphicsItemFlag flag, bool value)
{
  QGraphicsItem::setFlag(flag,value);
}

/*
 * Write the rotated step contents (ROTSTEP applied, camera angles not applied)
 * to <tmp>/csip_<stepKey>.ldr when missing or out of date.
 * Returns the file name without path, or an empty string on failure.
 */
QString CsiItem::writePreviewCsiFile(const QString &stepKey)
{
    if (stepKey.isEmpty())
        return QString();

    const QString csiFileName = QString("csip_%1.ldr").arg(QString(stepKey).replace(";","_"));

    // Check if CSI file date modified is older than model file (on the stack) date modified
    bool csiOutOfDate = false;
    const QString csiFile = QString("%1/%2/%3").arg(QDir::currentPath(), Paths::tmpDir, csiFileName);
    QFile csi(csiFile);
    bool csiExist = csi.exists();
    if (csiExist) {
        QString parentModelName = step->parent->modelName();
        QDateTime lastModified = QFileInfo(csiFile).lastModified();
        QStringList parsedStack = step->submodelStack();
        parsedStack << parentModelName;
        if ( ! isOlder(parsedStack,lastModified)) {
            csiOutOfDate = true;
            emit gui->messageSig(LOG_TRACE,tr("CSI file out of date %1.").arg(csiFileName));
            if (! csi.remove()) {
                emit gui->messageSig(LOG_ERROR,tr("Failed to remove out of date CSI file %1.").arg(csiFileName));
            }
        }
    }

    if (!csiExist || csiOutOfDate) {
        const QStringList content = gui->getViewerStepRotatedContents(stepKey);
        if (content.size()) {
            QFile file(csiFile);
            if ( ! file.open(QFile::WriteOnly | QFile::Text)) {
                emit gui->messageSig(LOG_ERROR,tr("Cannot open file %1 for writing: %2")
                                                  .arg(csiFile, file.errorString()));
                return QString();
            }
            QTextStream out(&file);
            for (int i = 0; i < content.size(); i++) {
                QString line = content[i];
                out << line << lpub_endl;
            }
            file.close();
        } else {
            return QString();
        }
    }



    return csiFileName;
}

void CsiItem::previewCsi(bool useDockable) {
    const QString csiFileName = writePreviewCsiFile(gui->getViewerStepKey());
    if (csiFileName.isEmpty())
        return;

    const int colorCode = LDRAW_MATERIAL_COLOUR;

    lcPreferences& Preferences = lcGetPreferences();
    bool dockable = Preferences.mPreviewPosition == lcPreviewPosition::Dockable && useDockable;
    QPoint position;
    if (!dockable) {
        QPointF sceneP;
        switch (Preferences.mPreviewLocation)
        {
        case lcPreviewLocation::TopRight:
            sceneP = mapToScene(boundingRect().topRight());
            break;
        case lcPreviewLocation::TopLeft:
            sceneP = mapToScene(boundingRect().topLeft());
            break;
        case lcPreviewLocation::BottomRight:
            sceneP = mapToScene(boundingRect().bottomRight());
            break;
        default:
            sceneP = mapToScene(boundingRect().bottomLeft());
            break;
        }
        QGraphicsView *view = scene()->views().first();
        QPoint viewP = view->mapFromScene(sceneP);
        position = view->viewport()->mapToGlobal(viewP);
    } else {
        gui->RaisePreviewDockWindow();
    }

    gui->PreviewPiece(csiFileName, colorCode, dockable, QRect(), position);
}

/*
 * On-page 3D view of an assembly (double-click on the assembly image).
 *
 * An lcPreview is shown as a child widget of the page view, exactly over the
 * assembly image. Left drag rotates, middle or right drag pans, the wheel zooms.
 * A click outside the 3D view (or Enter) stores the camera latitude/longitude
 * as LOCAL 'ASSEM CAMERA_ANGLES' meta of the step, Esc discards the rotation.
 * If the assembly is not completely visible, because it was zoomed or panned,
 * the visible section is stored too (see viewsection.h).
 * The CsiItem can be deleted before this object: the page is redrawn when the
 * meta is written, which deletes all page items.
 */
class CsiRotateView : public QObject
{
public:
    static CsiRotateView *active;

    CsiRotateView(CsiItem          *item,
                  QGraphicsView    *view,
                  lcViewWidget     *widget,
                  lcPreview        *preview,
                  const Where      &topOfStep,
                  const Where      &bottomOfStep,
                  const CameraAnglesMeta &cameraAngles,
                  bool              assembledImage)
        : QObject(view),
          mItem(item),
          mView(view),
          mWidget(widget),
          mPreview(preview),
          mTopOfStep(topOfStep),
          mBottomOfStep(bottomOfStep),
          mCameraAngles(cameraAngles),
          mAssembledImage(assembledImage)
    {
        active = this;
        float distance;
        mPreview->GetCamera()->GetAngles(mStartLatitude, mStartLongitude, distance);
        mHadSection   = ViewSection(item->step->csiStepMeta.viewSection.value()).isValid();
        mStartSection = section();
        // install after the double-click that opened this view has been delivered
        QTimer::singleShot(0, this, [this] { qApp->installEventFilter(this); });
        // the 3D view does not follow scrolling: confirm when the page view scrolls
        connect(mView->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] { finishLater(true); });
        connect(mView->verticalScrollBar(),   &QScrollBar::valueChanged, this, [this] { finishLater(true); });
    }

    static void store(const Where &topOfStep, const Where &bottomOfStep, CameraAnglesMeta &cameraAngles, bool assembledImage)
    {
        const Where here = cameraAngles.here();
        const bool metaInRange = here.modelName == topOfStep.modelName &&
                                 here.lineNumber >= topOfStep.lineNumber &&
                                 here.lineNumber <= bottomOfStep.lineNumber;
        if (assembledImage && !metaInRange) {
            // directly after CALLOUT BEGIN: the meta must precede the submodel line
            lpub->mi.appendMeta(topOfStep, cameraAngles.format(true/*local*/, false/*global*/));
        } else {
            lpub->mi.setMetaTopOf(topOfStep, bottomOfStep, &cameraAngles,
                                  1/*append*/, true/*local*/, false/*askLocal*/);
        }
    }

    ~CsiRotateView() override
    {
        qApp->removeEventFilter(this);
        if (active == this)
            active = nullptr;
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        // the same event is also sent to QWindow objects: only look at widgets
        QWidget *widget = qobject_cast<QWidget *>(object);
        if (!widget || mFinishing)
            return false;

        const bool inside = widget == mWidget || mWidget->isAncestorOf(widget);

        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
            if (!inside) {
                finishLater(true);  // let the event through
            } else if (event->type() == QEvent::Wheel) {
                zoom(static_cast<QWheelEvent *>(event)->angleDelta().y() / 120.0);
                event->accept();
                return true;
            }
            break;
        case QEvent::MouseMove:
            if (inside && (static_cast<QMouseEvent *>(event)->buttons() & (Qt::MiddleButton | Qt::RightButton)))
                setMoved();
            break;
        case QEvent::MouseButtonRelease:
            // the rotation can be saved, it is stored before
            if (inside && isRotated())
                lpub->getAct("saveAct.1")->setEnabled(true);
            break;
        case QEvent::KeyPress: {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Escape) {
                finishLater(false);
                return true;
            }
            if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                finishLater(true);
                return true;
            }
            break;
        }
        default:
            break;
        }
        return false;
    }

private:
    /* the view was zoomed or panned */
    void setMoved()
    {
        mMoved = true;
        if (Preferences::preferredRenderer == RENDERER_NATIVE)
            lpub->getAct("saveAct.1")->setEnabled(true);
    }

    /*
     * Zoom like a magnifier: the camera stays where it is, so it does not get into the assembly
     * and the perspective does not change
     */
    void zoom(double steps)
    {
        if (steps == 0.0)
            return;
        lcCamera *camera = mPreview->GetCamera();
        camera->m_fovy = float(qBound(0.2, double(camera->m_fovy) * std::pow(0.88, steps), 120.0));
        mPreview->Redraw();
        setMoved();
    }

    /* the section of the assembly that is visible now */
    ViewSection section() const
    {
        if (!mItem || Preferences::preferredRenderer != RENDERER_NATIVE)
            return ViewSection();
        const float dpi = resolutionType() == DPI ? resolution() : resolution() * 2.54f;
        return ViewSection::ofCamera(mPreview->GetCamera(), mWidget->size(), mItem->step->csiPixmap.size(),
                                     mItem->step->csiStepMeta.modelScale.value(), dpi);
    }

    bool isRotated() const
    {
        float latitude = 0.0f, longitude = 0.0f, distance;
        mPreview->GetCamera()->GetAngles(latitude, longitude, distance);
        return std::isfinite(latitude) && std::isfinite(longitude) &&
                (qAbs(latitude  - mStartLatitude)  >= 0.5f ||
                 qAbs(longitude - mStartLongitude) >= 0.5f);
    }

    void finishLater(bool accept)
    {
        if (mFinishing)
            return;
        mFinishing = true;
        mAccept = accept;
        QTimer::singleShot(0, this, [this] { finish(); });
    }

public:
    void finish()
    {
        // it can already be closed by finishRotateView
        if (!mWidget)
            return;
        mFinishing = true;
        const bool accept = mAccept;

        float latitude = 0.0f, longitude = 0.0f, distance;
        mPreview->GetCamera()->GetAngles(latitude, longitude, distance);
        const bool changed = isRotated();

        // keep the visible section, but only if the assembly is not completely visible
        bool sectionChanged = false;
        QStringList sectionValues;
        if (accept && (mMoved || mHadSection)) {
            const ViewSection visible = section();
            if (visible.isValid() && !visible.isSame(mStartSection)) {
                mPreview->GetCamera()->m_fovy = ViewSection::defaultFieldOfView();
                mPreview->ZoomExtents();
                if (!visible.contains(section(), mPreview->GetCamera()))
                    sectionValues = visible.values();
                sectionChanged = mHadSection || !sectionValues.isEmpty();
            }
        }

        // the widget owns the preview
        mWidget->hide();
        mWidget->deleteLater();
        mWidget = nullptr;
        mPreview = nullptr;
        if (active == this)
            active = nullptr;

        if (accept && (changed || sectionChanged)) {
            CameraAnglesData data = mCameraAngles.value();
            data.cameraView      = CameraViews::Default; // plain '<latitude> <longitude>'
            data.customViewpoint = false;
            data.angles[0]       = float(qRound(latitude));
            data.angles[1]       = float(qRound(longitude));
            mCameraAngles.setValue(data);
            if (mItem)
                StepCamera::setView(mItem, changed ? &data : nullptr, sectionChanged ? &sectionValues : nullptr);
            else if (Step *step = StepCamera::groupStep(mTopOfStep))
                StepCamera::setGroupStep(step, data);
            else
                store(mTopOfStep, mBottomOfStep, mCameraAngles, mAssembledImage);
        }

        deleteLater();
    }

private:
    QPointer<CsiItem> mItem;
    QGraphicsView    *mView;
    lcViewWidget     *mWidget;
    lcPreview        *mPreview;
    Where             mTopOfStep;
    Where             mBottomOfStep;
    CameraAnglesMeta  mCameraAngles;
    bool              mAssembledImage;
    float             mStartLatitude  = 0.0f;
    float             mStartLongitude = 0.0f;
    ViewSection       mStartSection;
    bool              mHadSection     = false;
    bool              mMoved          = false;
    bool              mFinishing      = false;
    bool              mAccept         = true;
};

CsiRotateView *CsiRotateView::active = nullptr;

void CsiItem::finishRotateView()
{
    if (CsiRotateView::active)
        CsiRotateView::active->finish();
}

void CsiItem::storeCameraAngles(CameraAnglesMeta cameraAngles)
{
    const bool assembledImage = isAssembledImage();
    CsiRotateView::store(assembledImage ? step->callout()->topOfCallout()    : step->topOfStep(),
                         assembledImage ? step->callout()->bottomOfCallout() : step->bottomOfStep(),
                         cameraAngles, assembledImage);
}

/*
 * True for the inset image of a submodel (CALLOUT BEGIN ASSEMBLED or ROTATED). Its step belongs to a generated model, so its
 * settings are stored in the parent model, between CALLOUT BEGIN and END.
 */
bool CsiItem::isAssembledImage()
{
    if (!step || !step->calledOut)
        return false;
    Callout *callout = step->callout();
    return callout && callout->meta.LPub.callout.begin.value() != CalloutBeginMeta::Unassembled;
}

/*
 * Del removes an assembled image from the parent page.
 */
void CsiItem::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers() & ~Qt::KeypadModifier;
    if (event->key() == Qt::Key_Delete && mods == Qt::NoModifier && isAssembledImage()) {
        event->accept();
        Callout *callout = step->callout();
        removeCallout(callout->modelName(), callout->topOfCallout(), callout->bottomOfCallout());
        return; // the page is redrawn, do not touch this item anymore
    }
    event->ignore();
}

void CsiItem::startRotateView()
{
    if (CsiRotateView::active || !scene() || scene()->views().isEmpty() || !step)
        return;

    const QString csiFileName = writePreviewCsiFile(step->viewerStepKey);
    if (csiFileName.isEmpty()) {
        emit gui->messageSig(LOG_WARNING, tr("3D view of the assembly is not available for this step."));
        return;
    }

    QGraphicsView *view = scene()->views().first();

    // place the 3D view over the assembly image, at least 200 x 150 pixels
    QRect rect = view->mapFromScene(sceneBoundingRect()).boundingRect();
    const QSize minSize(200, 150);
    if (rect.width() < minSize.width() || rect.height() < minSize.height()) {
        const QPoint center = rect.center();
        rect.setSize(rect.size().expandedTo(minSize));
        rect.moveCenter(center);
    }
    rect = rect.intersected(view->viewport()->rect());
    if (rect.width() < 50 || rect.height() < 50)
        return;

    lcPreview *preview = new lcPreview();
    lcViewWidget *widget = new lcViewWidget(view->viewport(), preview); // takes ownership of preview

    // lcPreview loads a model file from the preview load path
    lcPreferences &lcPrefs = lcGetPreferences();
    const QString savedLoadPath = lcPrefs.mPreviewLoadPath;
    lcPrefs.mPreviewLoadPath = QString("%1/%2").arg(QDir::currentPath(), Paths::tmpDir);
    const bool loaded = preview->SetCurrentPiece(csiFileName, LDRAW_MATERIAL_COLOUR);
    lcPrefs.mPreviewLoadPath = savedLoadPath;

    if (!loaded) {
        delete widget;
        emit gui->messageSig(LOG_WARNING, tr("3D view of the assembly failed to load %1.").arg(csiFileName));
        return;
    }

    widget->setGeometry(rect);
    widget->setFocusPolicy(Qt::StrongFocus);
    widget->setToolTip(tr("Rotate: left mouse button, pan: middle or right mouse button, zoom: wheel\n"
                          "Click outside or press Enter to keep the view, Esc to cancel.\n"
                          "The page shows only what is visible here"));
    const qreal dpr = widget->devicePixelRatioF();
    preview->SetSize(int(rect.width() * dpr), int(rect.height() * dpr));

    // start with the camera of the assembly image
    CameraAnglesMeta &cameraAngles = step->csiStepMeta.cameraAngles;
    const CameraViews::CameraView cameraView = cameraAngles.cameraView();
    const bool namedViewpoint = cameraView <= CameraViews::Home &&
                                !(cameraView == CameraViews::Home && cameraAngles.customViewpoint());
    if (namedViewpoint) {
        preview->SetViewpoint(static_cast<lcViewpoint>(cameraView));
    } else {
        float latitude, longitude, distance;
        preview->GetCamera()->GetAngles(latitude, longitude, distance);
        preview->SetViewpointLatLon(cameraAngles.value(0), cameraAngles.value(1), distance, false/*ApplyZoomExtents*/);
    }
    preview->SetProjection(StepCamera::isOrtho(step->csiStepMeta.isOrtho));
    preview->ZoomExtents();
    const ViewSection section(step->csiStepMeta.viewSection.value());
    if (section.isValid() && Preferences::preferredRenderer == RENDERER_NATIVE)
        section.applyTo(preview->GetCamera(), rect.size());

    const bool assembledImage = isAssembledImage();
    new CsiRotateView(this, view, widget, preview,
                      assembledImage ? step->callout()->topOfCallout()    : step->topOfStep(),
                      assembledImage ? step->callout()->bottomOfCallout() : step->bottomOfStep(),
                      cameraAngles, assembledImage);

    widget->show();
    widget->raise();
    widget->setFocus();
}

void CsiItem::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
    QMenu menu;
    const QString name    = tr("Assembly");
    bool dividerDetected  = false;
    bool offerStepDivider = false;
    bool fullContextMenu  = step->displayStep == DT_DEFAULT;
    bool allowLocal       = (parentRelativeType != StepGroupType) && (parentRelativeType != CalloutType);
    Boundary boundary     = step->boundary();
    Step    *lastStep     = nullptr;
    int numOfSteps        = numSteps(step->top.modelName);
    int maxSteps          = 0;
    int lastStepNumber    = 0;

    QAction *addNextStepAction         = nullptr;
    QAction *addNextStepsAction        = nullptr;
    if (fullContextMenu  &&
        step->stepNumber.number != numOfSteps &&
        (parentRelativeType == SingleStepType ||
         (parentRelativeType == StepGroupType &&  (boundary & EndOfSteps)))) {
        AbstractStepsElement *range = lpub->page.list[lpub->page.list.size()-1];
        if (range->relativeType == RangeType) {
            AbstractRangeElement *rangeElement = range->list[range->list.size()-1];
            if (rangeElement->relativeType == StepType) {
                lastStep = dynamic_cast<Step *> (rangeElement);
                lastStepNumber = lastStep->stepNumber.number;
                maxSteps = numSteps(lastStep->topOfStep().modelName);
                if (lastStepNumber != maxSteps) {
                    addNextStepAction  = lpub->getAct("addNextStepAction.1");
                    commonMenus.addAction(addNextStepAction,menu);
                }
                if ((maxSteps - lastStepNumber) >= 2) {
                    addNextStepsAction = lpub->getAct("addNextStepsAction.1");
                    commonMenus.addAction(addNextStepsAction,menu);
                }
            }
        }
    }

    QAction *addPrevStepAction         = nullptr;
    if ( fullContextMenu  &&
         step->stepNumber.number > 1 &&
        (parentRelativeType == SingleStepType ||
        (parentRelativeType == StepGroupType && (boundary & StartOfSteps)))) {
        addPrevStepAction              = lpub->getAct("addPrevStepAction.1");
        commonMenus.addAction(addPrevStepAction,menu);
    }

    QAction *removeStepAction          = nullptr;
    if (parentRelativeType == StepGroupType &&
        (boundary & (StartOfSteps | EndOfSteps))) {
        removeStepAction               = lpub->getAct("removeStepAction.1");
        if (boundary & StartOfSteps) {
            removeStepAction->setStatusTip(tr("Move this step from this page to the previous page"));
            removeStepAction->setWhatsThis(tr("Remove this Step:\n  Move this step from this page to the previous page"));
        }
        commonMenus.addAction(removeStepAction,menu);
    }

    Where topOfStep     = step->topOfStep();
    Where bottomOfStep  = step->bottomOfStep();
    Where topOfSteps    = step->topOfSteps();
    Where bottomOfSteps = step->bottomOfSteps();

    Callout *callout    = step->callout();

    if (parentRelativeType == StepGroupType) {
        Where walk = topOfStep;
        Where walk2 = walk;
        Rc rc = scanForward(walk,StepMask);
        Rc rc2 = scanForward(walk2,StepGroupDividerMask|StepMask);
        offerStepDivider = rc2 == StepGroupDividerRc;
        if (rc == StepRc || rc == RotStepRc) {
            ++walk;
            rc = scanForward(walk,StepGroupDividerMask|StepMask);
            dividerDetected = rc == StepGroupDividerRc;
        }
    }

    QAction *addDividerPointerAction   = nullptr;
    if (dividerDetected) {
        addDividerPointerAction = lpub->getAct("addDividerPointerAction.1");
        commonMenus.addAction(addDividerPointerAction,menu);
    }

    QAction *movePrevAction            = nullptr;
    QAction *moveNextAction            = nullptr;
    QAction *addDividerAction          = nullptr;
    QAction *allocAction               = nullptr;
    AllocEnc allocType = step->parent->allocType();
    if (parentRelativeType == StepGroupType || parentRelativeType == CalloutType) {
        if ((boundary & StartOfRange) && ! (boundary & StartOfSteps)) {
            movePrevAction             = lpub->getAct("movePrevAction.1");
            if (allocType == Vertical) {
                movePrevAction->setText(tr("Add to Previous Column"));
                movePrevAction->setWhatsThis(tr("Add to Previous Column:\n"
                                                "  Move this step to the previous column"));
            }
            commonMenus.addAction(movePrevAction,menu);
        }

        if ((boundary & EndOfRange) && ! (boundary & EndOfSteps)) {
            moveNextAction             = lpub->getAct("moveNextAction.1");
            if (allocType == Vertical) {
                moveNextAction->setText(tr("Add to Next Column"));
                moveNextAction->setWhatsThis(tr("Add to Next Column:\n"
                                                "  Remove this step from its current column,\n"
                                                "  and put it in the column to the right"));
            }
            commonMenus.addAction(moveNextAction,menu);
        }

        if ( ! (boundary & EndOfRange) && ! (boundary & EndOfSteps) && ! dividerDetected) {
            addDividerAction           = lpub->getAct("addDividerAction.1");
            if (allocType == Vertical) {
                addDividerAction->setWhatsThis(tr("Add Divider:\n"
                                               "  Before step - Place a divider at the top of this step\n"
                                               "  After step  - Put the step(s) after this into a new column"));
            }
            commonMenus.addAction(addDividerAction,menu);
        }

        if (allocType == Vertical) {
            allocAction                = lpub->getAct("displayRowsAction.1");
        } else {
            allocAction                = lpub->getAct("displayColumnsAction.1");
        }
        commonMenus.addAction(allocAction,menu,tr("Step"));
    }

    QAction *placementAction           = nullptr;
    if (fullContextMenu  && parentRelativeType == SingleStepType) {
        placementAction                = lpub->getAct("placementAction.1");
        PlacementData placementData    = placement.value();
        placementAction->setWhatsThis(commonMenus.naturalLanguagePlacementWhatsThis(relativeType,placementData,name));
        commonMenus.addAction(placementAction,menu,name);
    }

    QAction *addCsiAnnoAction          = nullptr;
    QAction *refreshCsiAnnoAction      = nullptr;
    QAction *showCsiAnnoAction         = nullptr;
    if (fullContextMenu && meta->LPub.assem.annotation.display.value()) {
        if (!step->csiAnnotations.size()) {
            addCsiAnnoAction           = lpub->getAct("addCsiAnnoAction.1");
            commonMenus.addAction(addCsiAnnoAction,menu);
        } else {
            refreshCsiAnnoAction       = lpub->getAct("refreshCsiAnnoAction.1");
            commonMenus.addAction(refreshCsiAnnoAction,menu);
        }

        if (hiddenAnnotations) {
            showCsiAnnoAction          = lpub->getAct("showCsiAnnoAction.1");
            commonMenus.addAction(showCsiAnnoAction,menu);
        }
    }

    // how the submodels in this step are shown
    if (isAssembledImage())
        SubmodelUsages::addToMenu(menu,callout->topOfCallout().modelName,
                                  callout->topOfCallout().lineNumber,callout->bottomOfCallout().lineNumber);
    else if (fullContextMenu)
    {
        SubmodelUsages::addToMenu(menu,topOfStep.modelName,topOfStep.lineNumber,bottomOfStep.lineNumber);
        if (step->stepNumber.number == 1)
            SubmodelUsages::addPreviewToMenu(menu,topOfStep.modelName);
    }

    QAction *removeAssembledAction     = nullptr;
    if (isAssembledImage()) {
        removeAssembledAction          = commonMenus.addAction(menu,QIcon(":/resources/remove.png"),tr("Remove Assembled Image"));
        removeAssembledAction->setStatusTip(tr("Remove this assembled image from the page"));
    }

    QAction *cameraAnglesAction        = lpub->getAct("cameraAnglesAction.1");
    commonMenus.addAction(cameraAnglesAction,menu,name);
    StepCamera::addToMenu(menu,this);

    QAction *cameraFoVAction           = lpub->getAct("cameraFoVAction.1");
    commonMenus.addAction(cameraFoVAction,menu,name);

    QAction *scaleAction               = lpub->getAct("scaleAction.1");
    commonMenus.addAction(scaleAction,menu,name);

    QAction *marginsAction             = lpub->getAct("marginAction.1");

    QString whatsThis;
    switch (parentRelativeType)
    {
      case SingleStepType:
        whatsThis = tr("Change Assembly Margins:\n"
                       "Margins are the empty space around this assembly picture.\n"
                       "You can change the margins if things are too close together,\n"
                       "or too far apart. ");
        marginsAction->setWhatsThis(whatsThis);
        break;
      case StepGroupType:
        whatsThis = tr("Change Assembly Margins:\n"
                       "Margins are the empty space around this assembly picture.\n"
                       "You can change the margins if things are too close together,\n"
                       "or too far apart. You can change the margins around the\n"
                       "whole group of steps, by clicking the menu button with your\n"
                       "cursor near this assembly image, and using that\n"
                       "\"Change Step Group Margins\" menu");
        marginsAction->setWhatsThis(whatsThis);
        break;
      case CalloutType:
        whatsThis = tr("Change Assembly Margins:\n"
                       "Margins are the empty space around this assembly picture.\n"
                       "You can change the margins if things are too close together,\n"
                       "or too far apart. You can change the margins around callout\n"
                       "this step is in, by putting your cursor on the background\n"
                       "of the callout, clicking the menu button, and using that\n"
                       "\"Change Callout Margins\" menu");
        marginsAction->setWhatsThis(whatsThis);
        break;
      default:
        break;
    }
    commonMenus.addAction(marginsAction,menu,name);

    QAction *insertRotateIconAction    = nullptr;
    if (fullContextMenu) {
        if (! step->placeRotateIcon) { // rotate icon already in place so don't show menu item
            if (parentRelativeType != CalloutType ||
                meta->LPub.callout.begin.mode == CalloutBeginMeta::Unassembled) {
                insertRotateIconAction = lpub->getAct("insertRotateIconAction.1");
                commonMenus.addAction(insertRotateIconAction,menu);
            }
        }
    }

    // parts list of this step was removed (Del key on the parts list)
    QAction *addStepPliAction          = nullptr;
    if (fullContextMenu && !step->pli.pliMeta.show.value()) {
        addStepPliAction               = commonMenus.addAction(menu,QIcon(":/resources/partslist.png"),tr("Add Parts List"));
        addStepPliAction->setStatusTip(tr("Show the parts list of this step again"));
    }

    QAction *addPagePointerAction      = lpub->getAct("addPagePointerAction.1");
    commonMenus.addAction(addPagePointerAction,menu);

    QAction *setHighlightStepAction    = lpub->getAct("highlightStepAction.1");
    setHighlightStepAction->setEnabled(meta->LPub.highlightStep.setup.value());
    commonMenus.addAction(setHighlightStepAction,menu,name);

    QAction *setFadeStepsAction        = lpub->getAct("fadeStepsAction.1");
    setFadeStepsAction->setEnabled(meta->LPub.fadeSteps.setup.value());
    commonMenus.addAction(setFadeStepsAction,menu,name);

    QAction *rendererAction            = lpub->getAct("preferredRendererAction.1");
    commonMenus.addAction(rendererAction,menu,name);

    QAction *refreshStepCacheAction    = lpub->getAct("refreshStepCacheAction.1");
    commonMenus.addAction(refreshStepCacheAction,menu,name);

    QAction *rendererArgumentsAction   = nullptr;
    QAction *povrayRendererArgumentsAction = nullptr;
    bool usingPovray = Preferences::preferredRenderer == RENDERER_POVRAY;
    if (Preferences::preferredRenderer != RENDERER_NATIVE) {
        rendererArgumentsAction        = lpub->getAct("rendererArgumentsAction.1");
        commonMenus.addAction(rendererArgumentsAction,menu,name);
        if (usingPovray) {
            povrayRendererArgumentsAction = lpub->getAct("povrayRendererArgumentsAction.1");
            commonMenus.addAction(povrayRendererArgumentsAction,menu,name);
        }
    }

    QAction *noStepAction              = lpub->getAct("noStepAction.1");
    QString display                    = fullContextMenu ? tr("Step") :
                                         step->displayStep == DT_MODEL_DEFAULT
                                         ? tr("Display Model")
                                         : step->displayStep == DT_MODEL_DISPLAY
                                             ? tr("Custom Model")
                                             : step->displayStep == DT_MODEL_FINAL
                                                 ? tr("Final Model")
                                                 : tr("Page");

    noStepAction->setText(tr("Do Not Show This %1").arg(display));
    commonMenus.addAction(noStepAction,menu);

    QAction *previewCsiAction          = lpub->getAct("previewPartAction.1");
    lcPreferences& Preferences         = lcGetPreferences();
    previewCsiAction->setEnabled(Preferences.mPreviewEnabled);
    commonMenus.addAction(previewCsiAction,menu,name);

    // Build modification actions
    bool canUpdatePreview = true;
    if (LPub::viewerStepKey != step->viewerStepKey) {
        lpub->setCurrentStep(step);
        gui->showLine(step->topOfStep());
        if (gui->saveBuildModification()) {
            canUpdatePreview = false;
            loadTheViewer(false/*override*/, false/*zoomExtents*/);
        }
    }

    gui->enableVisualBuildModActions();

    // the parts are found in the model of the 3D viewer
    if (!isAssembledImage())
        PartMarks::addToMenu(menu,this,mapFromScene(event->scenePos()));

    QAction *applyBuildModAction       = nullptr;
    QAction *removeBuildModAction      = nullptr;
    QAction *deleteBuildModAction      = nullptr;
    QAction *deleteBuildModActionAction= nullptr;
    if (Preferences::buildModEnabled) {
        menu.addSeparator();
        // these trigger the gui slot so nothing is done in selectedAction below
        applyBuildModAction            = lpub->getAct("ApplyBuildModAct.4");
        commonMenus.addAction(applyBuildModAction,menu);

        removeBuildModAction           = lpub->getAct("RemoveBuildModAct.4");
        commonMenus.addAction(removeBuildModAction,menu);

        deleteBuildModAction           = lpub->getAct("DeleteBuildModAct.4");
        commonMenus.addAction(deleteBuildModAction,menu);

        deleteBuildModActionAction     = lpub->getAct("DeleteBuildModActionAct.4");
        commonMenus.addAction(deleteBuildModActionAction,menu);
    }

    QAction *resetViewerImageAction    = nullptr;
    if (canUpdatePreview) {
        menu.addSeparator();
        resetViewerImageAction         = lpub->getAct("resetViewerImageAction.1");
        commonMenus.addAction(resetViewerImageAction,menu,name);
    }

    QAction *copyCsiImagePathAction    = nullptr;
#ifndef QT_NO_CLIPBOARD
    menu.addSeparator();
    copyCsiImagePathAction             = lpub->getAct("copyToClipboardAction.1");
    commonMenus.addAction(copyCsiImagePathAction,menu,name);
#endif

    QAction *viewCSIFileAction         = lpub->getAct("viewCSIFileAction.1");
    viewCSIFileAction->setText(tr("View %1 Assembly File")
                                   .arg(step->displayStep >= DT_MODEL_DEFAULT ? display : tr("%1 %2").arg(display).arg(step->stepNumber.number)));
    commonMenus.addAction(viewCSIFileAction,menu);

#ifdef QT_DEBUG_MODE
    QAction *view3DViewerFileAction    = lpub->getAct("view3DViewerFileAction.1");
    view3DViewerFileAction->setText(tr("View %1 Assembly Visual Editor File")
                                        .arg(step->displayStep >= DT_MODEL_DEFAULT ? display : tr("%1 %2").arg(display).arg(step->stepNumber.number)));
    commonMenus.addAction(view3DViewerFileAction,menu);
#endif

    PositionLock::addToMenu(menu,this);
    StepDrag::addToMenu(menu,this);

    QAction *selectedAction            = menu.exec(event->screenPos());

    if ( ! selectedAction || SubmodelUsages::trigger(selectedAction) || PositionLock::trigger(selectedAction) ||
         StepDrag::trigger(selectedAction,this) || StepCamera::trigger(selectedAction,this) || PartMarks::trigger(selectedAction) ) {
        return;
    }

    if (selectedAction == previewCsiAction) {
          previewCsi(true /*previewCsiAction*/);
    } else if (removeAssembledAction && selectedAction == removeAssembledAction) {
        removeCallout(callout->modelName(), callout->topOfCallout(), callout->bottomOfCallout());
    } else if (addStepPliAction && selectedAction == addStepPliAction) {
        setStepPliShow(topOfStep,bottomOfStep,&step->pli.pliMeta.show,true);
    } else if (selectedAction == addPrevStepAction) {
        StepCamera::addPrevStep(step,topOfSteps);
    } else if (selectedAction == addNextStepAction) {
        StepCamera::addNextSteps(lastStep,topOfSteps,bottomOfSteps,1);
    } else if (selectedAction == addNextStepsAction) {
        bool ok;
        int maxNextSteps = maxSteps - lastStepNumber;
        int numOfSteps = QInputDialog::getInt(gui,QMessageBox::tr("Next Steps"),QMessageBox::tr("Number of next steps"),maxNextSteps,1,maxNextSteps,1,&ok);
        if (ok)
            StepCamera::addNextSteps(lastStep,lastStep->topOfSteps(),lastStep->bottomOfSteps(),numOfSteps);
    } else if (selectedAction == removeStepAction) {
        if (boundary & StartOfSteps) {
            deleteFirstMultiStep(topOfSteps);
        } else {
            deleteLastMultiStep(topOfSteps,bottomOfSteps);
        }
    } else if (selectedAction == cameraFoVAction) {
        changeCameraFOV(tr("%1 Field Of View").arg(name),
                        tr("Camera FOV"),
                        topOfStep,
                        bottomOfStep,
                        &step->csiStepMeta.cameraFoV,
                        &step->csiStepMeta.cameraZNear,
                        &step->csiStepMeta.cameraZFar,
                        1,allowLocal);
    } else if (selectedAction == cameraAnglesAction) {
        if (StepCamera::groupSteps(step).contains(step)) {
            CameraAnglesData data = step->csiStepMeta.cameraAngles.value();
            if (CameraAnglesDialog::getCameraAngles(tr("%1 Camera Angles").arg(name), data, gui))
                StepCamera::setGroupStep(step, data);
        } else {
            changeCameraAngles(tr("%1 Camera Angles").arg(name),
                               topOfStep,
                               bottomOfStep,
                               &step->csiStepMeta.cameraAngles,
                               1,allowLocal);
        }
    } else if (selectedAction == movePrevAction) {

        addToPrev(parentRelativeType,topOfStep);

    } else if (selectedAction == moveNextAction) {

        addToNext(parentRelativeType,topOfStep);

    } else if (selectedAction == addDividerAction) {

        addDivider(parentRelativeType,bottomOfStep,divider,allocType,offerStepDivider);

    } else if (selectedAction == addPagePointerAction) {

        PlacementMeta pointerPlacement = meta->LPub.pointerBase.placement;
        bool ok = setPointerPlacement(&pointerPlacement,
                                      parentRelativeType,
                                      PagePointerType,
                                      tr("%1 Pointer Placement").arg(name));
        if (ok) {
            addPointerTip(meta,topOfStep,bottomOfStep,pointerPlacement.value().placement,PagePointerRc);
        }
    } else if (selectedAction == addDividerPointerAction) {

          PlacementEnc placement = Center;
          addPointerTip(meta,topOfStep,bottomOfStep,placement,StepGroupDividerPointerRc);

    } else if (selectedAction == resetViewerImageAction) {
        if (gui->saveBuildModification())
            loadTheViewer(true/*override*/, Preferences::buildModEnabled/*zoomExtents*/);
    } else if (selectedAction == allocAction) {
        if (parentRelativeType == StepGroupType) {
            changeAlloc(topOfSteps,
                        bottomOfSteps,
                        step->allocMeta());
        } else {
            changeAlloc(callout->topOfCallout(),
                        callout->bottomOfCallout(),
                        step->allocMeta());
        }

    } else if (selectedAction == placementAction) {
        changePlacement(parentRelativeType,
                        CsiType,
                        tr("%1 Placement").arg(name),
                        topOfStep,
                        bottomOfStep,
                        &step->csiPlacement.placement);
    } else if (selectedAction == rendererAction) {
        changePreferredRenderer(tr("%1 Preferred Renderer").arg(name),
                                topOfStep,
                                bottomOfStep,
                                &step->csiStepMeta.preferredRenderer);
    } else if (selectedAction == setFadeStepsAction) {
        setFadeSteps(tr("Fade Previous Step %1s").arg(name),
                      topOfStep,
                      bottomOfStep,
                      &step->csiStepMeta.fadeSteps);
    } else if (selectedAction == setHighlightStepAction) {
        setHighlightStep(tr("Highlight Step %1").arg(name),
                         topOfStep,
                         bottomOfStep,
                         &step->csiStepMeta.highlightStep);
    } else if (selectedAction == scaleAction) {
        changeFloatSpin(tr("%1 Scale").arg(name),
                        tr("Model Size"),
                        topOfStep,
                        bottomOfStep,
                        &step->csiStepMeta.modelScale,
                        0.01f,1,true, // step, append, checklocal
                        DoubleSpinScale);
    } else if (selectedAction == marginsAction) {
        changeMargins(tr("%1 Margins").arg(name),
                      topOfStep,
                      bottomOfStep,
                      &step->csiPlacement.margin);
    } else if (selectedAction == noStepAction) {
        appendMeta(topOfStep,"0 !LPUB NOSTEP");
    } else if (selectedAction == insertRotateIconAction) {
        insertRotateIcon(step);
    } else if (selectedAction == addCsiAnnoAction) {
        step->setCsiAnnotationMetas(*meta);
    } else if (selectedAction == refreshCsiAnnoAction) {
        step->setCsiAnnotationMetas(*meta,true);
    } else if (selectedAction == showCsiAnnoAction) {
        for (int i = 0; i < step->csiAnnotations.size(); ++i) {
            CsiAnnotation *ca = step->csiAnnotations[i];
            if (ca->caMeta.icon.value().hidden) {
                ca->caMeta.icon.value().hidden = false;
                step->csiAnnotations.replace(i,ca);
            }
        }
        hiddenAnnotations = false;
        step->setCsiAnnotationMetas(*meta,!hiddenAnnotations);
    } else if (selectedAction == rendererArgumentsAction) {
        const QString rendererLabel = tr("Add %1 Arguments")
                                         .arg(usingPovray ? tr("POV Generation"):
                                                            tr("%1 Renderer").arg(rendererNames[Render::getRenderer()]));
        StringMeta rendererArguments =
                   Render::getRenderer() == RENDERER_LDVIEW ? step->ldviewParms :
                   Render::getRenderer() == RENDERER_LDGLITE ? step->ldgliteParms :
                                 /*POV scene file generator*/  step->ldviewParms ;
        setRendererArguments(topOfStep,
                           bottomOfStep,
                           rendererLabel,
                           &rendererArguments);
    } else if (selectedAction == povrayRendererArgumentsAction) {
        setRendererArguments(topOfStep,
                           bottomOfStep,
                           rendererNames[Render::getRenderer()],
                           &step->povrayParms);
    } else if (selectedAction == refreshStepCacheAction) {
        if (step)
            clearStepCache(step, Options::CSI);
    } else if (selectedAction == copyCsiImagePathAction) {
        QObject::connect(copyCsiImagePathAction, SIGNAL(triggered()), gui, SLOT(updateClipboard()));
        copyCsiImagePathAction->setData(step->pngName);
        emit copyCsiImagePathAction->triggered();
    } else if (selectedAction == viewCSIFileAction) {
        QFontMetrics currentMetrics(gui->getEditModeWindow()->font());
        QString elidedModelName = currentMetrics.elidedText(step->topOfStep().modelName, Qt::ElideRight, gui->getEditModeWindow()->width());
        const QString modelName = tr("%1 Step %2").arg(elidedModelName).arg(step->stepNumber.number);
        QString csiFile = QDir::toNativeSeparators(QDir::currentPath() + "/" + Paths::tmpDir + "/csi.ldr");
        gui->displayFile(nullptr, Where(csiFile, 0), true/*editModelFile*/);
        gui->getEditModeWindow()->setWindowTitle(tr("Detached LDraw Viewer - %1").arg(modelName));
        gui->getEditModeWindow()->setReadOnly(true);
        gui->getEditModeWindow()->show();
    }
#ifdef QT_DEBUG_MODE
    else if (selectedAction == view3DViewerFileAction) {
        QFontMetrics currentMetrics(gui->getEditModeWindow()->font());
        QString elidedModelName = currentMetrics.elidedText(step->topOfStep().modelName, Qt::ElideRight, gui->getEditModeWindow()->width());
        const QString modelName = tr("%1 Step %2").arg(elidedModelName).arg(step->stepNumber.number);
        QString csiFilePath = QDir::currentPath() + "/" + Paths::tmpDir + "/csi.ldr";
        QStringList Keys    = LPub::getViewerStepKeys(true/*get Name*/, false/*PLI*/, step->viewerStepKey);
        if (Keys.size() > 2) {
            const QString Name  = Keys.at(BM_STEP_MODEL_KEY);
            QString csiFile     = QString("%1/viewer_csi_%2.ldr")
                                          .arg(QFileInfo(csiFilePath).absolutePath(),
                                               QString("%1_%2_%3_%4")
                                                       .arg(Name,
                                                            QString::number(lpub->ldrawFile.getSubmodelIndex(Name)),
                                                            Keys.at(BM_STEP_LINE_KEY),
                                                            Keys.at(BM_STEP_NUM_KEY)));
            gui->displayFile(nullptr, Where(csiFile, 0), true/*editModelFile*/);
            gui->getEditModeWindow()->setWindowTitle(tr("Detached LDraw Viewer - %1").arg(modelName));
            gui->getEditModeWindow()->setReadOnly(true);
            gui->getEditModeWindow()->show();
        }
    }
#endif
}

void CsiItem::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
    isHovered = !this->isSelected() && !mouseIsDown;
    QGraphicsItem::hoverEnterEvent(event);
}

void CsiItem::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
    isHovered = false;
    QGraphicsItem::hoverLeaveEvent(event);
}

void CsiItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
    QGraphicsItem::mouseDoubleClickEvent(event);
    if ( event->button() == Qt::LeftButton )
    {
        // rotate the assembly in a 3D view directly on the page
        startRotateView();
    }
}

void CsiItem::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    // an assembled image has no position of its own: let the callout around it be dragged
    if (event->button() == Qt::LeftButton && isAssembledImage()) {
        event->ignore();
        return;
    }

    mouseIsDown = true;
    QGraphicsItem::mousePressEvent(event);
    positionChanged = false;
    position = pos();
    if (event->button() == Qt::LeftButton) {
        placeGrabbers();
        stepDrag.begin(this);
    }

    if ( event->button() == Qt::LeftButton ) {
        bool lineShown = false;
        if ((lineShown = gui->saveBuildModification()))
            loadTheViewer();
        if (!lineShown)
            gui->showLine(step->topOfStep());
    }

    //  update();
}

void CsiItem::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    if (stepDrag.move(event->scenePos() - event->buttonDownScenePos(Qt::LeftButton),
                      (event->screenPos() - event->buttonDownScreenPos(Qt::LeftButton)).manhattanLength())) {
        placeGrabbers();
        return;
    }
    if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
        QPoint delta(int(pos().x() - position.x() + 0.5),
                     int(pos().y() - position.y() + 0.5));

        if (delta.x() || delta.y()) {
            // callouts
            for (int i = 0; i < step->list.size(); i++) {
                Callout *callout = step->list[i];
                callout->drawTips(delta,CsiType);
            }
            // page pointers
            for (int i = 0; i < PP_POSITIONS; i++) {
                Positions position = Positions(i);
                PagePointer *pagePointer = step->page()->pagePointers.value(position);
                if (pagePointer)
                    pagePointer->drawTips(delta,this,CsiType);
            }
            // dividers
            for (int i = 0; i < step->page()->graphicsDividerPointerList.size(); i++) {
                DividerPointerItem *pointerItem = step->page()->graphicsDividerPointerList[i];
                int initiator = CsiType;
                Q_FOREACH (QGraphicsItem *item, pointerItem->collidingItems(Qt::IntersectsItemBoundingRect)) {
                    if (item == this)
                        pointerItem->drawTip(delta,initiator);
                }
            }
            positionChanged = true;
        }
        QGraphicsPixmapItem::mouseMoveEvent(event);
        placeGrabbers();
    }
}

void CsiItem::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    mouseIsDown = false;

    QGraphicsItem::mouseReleaseEvent(event);

    if (event->button() == Qt::LeftButton && stepDrag.end())
        return; // this item is deleted

    if (isSelected() && (flags() & QGraphicsItem::ItemIsMovable)) {
        if (positionChanged) {
            beginMacro(QString("DragCsi"));
            if (step) {
                step->updateViewer = false; // nothing new to visualize

                PlacementData placementData = step->csiPlacement.placement.value();
                qreal topLeft[2] = { sceneBoundingRect().left(),  sceneBoundingRect().top() };
                qreal size[2]    = { sceneBoundingRect().width(), sceneBoundingRect().height() };
                calcOffsets(placementData,placementData.offsets,topLeft,size);
                step->csiPlacement.placement.setValue(placementData);

                QPoint deltaI(int(pos().x() - position.x()),
                              int(pos().y() - position.y()));

                updatePointers(deltaI);

                changePlacementOffset(step->topOfStep(),&step->csiPlacement.placement,CsiType);
            }
            endMacro();
        }
    }
}

/*
 * Keep the tips of callout, page and divider pointers that point at this
 * assembly in place after the assembly moved by delta.
 */
void CsiItem::updatePointers(QPoint delta)
{
    // callouts
    for (int i = 0; i < step->list.size(); i++) {
        Callout *callout = step->list[i];
        callout->updatePointers(delta);
    }
    // page pointers
    for (int i = 0; i < PP_POSITIONS; i++) {
        Positions position = Positions(i);
        PagePointer *pagePointer = step->page()->pagePointers.value(position);
        if (pagePointer)
            pagePointer->updatePointers(delta,this);
    }
    // dividers
    for (int i = 0; i < step->page()->graphicsDividerPointerList.size(); i++) {
        DividerPointerItem *pointerItem = step->page()->graphicsDividerPointerList[i];
        Q_FOREACH (QGraphicsItem *item, pointerItem->collidingItems(Qt::IntersectsItemBoundingRect)) {
            if (item == this)
                pointerItem->updatePointer(delta);
        }
    }
}

/*
 * Resize grabbers: one in each corner of the selection frame. The corner
 * opposite to the dragged grabber stays fixed and the aspect ratio is kept.
 * On release (change) the new size is stored as LOCAL 'ASSEM MODEL_SCALE'
 * of the step and the new position as the assembly placement offset.
 * Coordinates are in the parent item's coordinates (scene if no parent).
 */
void CsiItem::placeGrabbers()
{
    if (!scene())
        return;

    // the layout of a step group or callout sets the size and the place of its assemblies, only the edges can be moved
    const bool movable = flags() & QGraphicsItem::ItemIsMovable;
    const QRectF rect = frame ? frameRect : mapRectToParent(boundingRect());
    const QPointF corners[numGrabbers] = {
        rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft() };
    const int which[numGrabbers] = {
        TopLeftOutsideCorner, TopRightOutsideCorner, BottomRightOutsideCorner, BottomLeftOutsideCorner };

    for (int i = 0; movable && i < numGrabbers; i++) {
        if (!grabbers[i]) {
            grabbers[i] = new Grabber(which[i], this, parentItem());
            grabbers[i]->setToolTip(tr("Drag to resize the assembly"));
            grabbers[i]->setScreenSize();
            if (!parentItem())
                scene()->addItem(grabbers[i]);
        }
        grabbers[i]->setPos(corners[i]);
        grabbers[i]->setVisible(isSelected());
    }
    grabbersVisible = movable && isSelected();

    if (!canMoveEdges())
        return;
    const QPointF middles[numEdges] = {
        QPointF(rect.center().x(), rect.top()), QPointF(rect.right(), rect.center().y()),
        QPointF(rect.center().x(), rect.bottom()), QPointF(rect.left(), rect.center().y()) };
    const int whichEdge[numEdges] = { TopOutside, RightOutside, BottomOutside, LeftOutside };
    // not if there is no space between the corners on the screen
    const qreal zoom = scene()->views().isEmpty() ? 1.0 : qAbs(scene()->views().first()->transform().m11());
    const bool space[2] = { rect.width() * zoom >= 36.0, rect.height() * zoom >= 36.0 };
    for (int i = 0; i < numEdges; i++) {
        if (!edgeGrabbers[i]) {
            edgeGrabbers[i] = new Grabber(whichEdge[i], this, parentItem());
            edgeGrabbers[i]->setToolTip(tr("Drag to move only this edge, the assembly keeps its size"));
            edgeGrabbers[i]->setScreenSize();
            edgeGrabbers[i]->setCursor(Grabber::cropCursor());
            if (!parentItem())
                scene()->addItem(edgeGrabbers[i]);
        }
        edgeGrabbers[i]->setPos(middles[i]);
        edgeGrabbers[i]->setVisible(isSelected() && (frame || space[i % 2]));
    }
}

QVariant CsiItem::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemSelectedChange)
        for (Grabber *grabber : edgeGrabbers)
            if (grabber && !value.toBool())
                grabber->setVisible(false);
    // the size of a step group can be changed when one of its assemblies is selected
    if (change == ItemSelectedHasChanged)
        if (MultiStepRangesBackgroundItem *group = dynamic_cast<MultiStepRangesBackgroundItem *>(parentItem()))
            group->placeGrabbers();
        else if (CalloutBackgroundItem *group = dynamic_cast<CalloutBackgroundItem *>(parentItem()))
            group->stepSelected();
    return ResizePixmapItem::itemChange(change, value);
}

/* the edges can be moved if the image was rendered with a known camera */
bool CsiItem::canMoveEdges()
{
    if (edgesMovable < 0)
        edgesMovable = step && Preferences::preferredRenderer == RENDERER_NATIVE &&
                       step->csiStepMeta.cameraName.value().isEmpty() &&
                       PartMarks::Projection::read(step->pngName).isValid();
    return edgesMovable > 0;
}

QRectF CsiItem::imageRect()
{
    return mapRectToParent(QRectF(offset(), QSizeF(pixmap().size())));
}

static bool isEdge(int which)
{
    return which == TopOutside || which == RightOutside || which == BottomOutside || which == LeftOutside;
}

void CsiItem::whichGrabber(int which)
{
    selectedGrabber = which;
    position        = pos();
    sizeChanged     = false;
    oldScale        = 1.0;
    if (isEdge(which)) {
        frameRect = imageRect();
        return;
    }
    resizeBaseSize  = boundingRect().size();

    setTransform(QTransform()); // start unscaled
    const QRectF rect = mapRectToParent(boundingRect());
    switch (which) {
    case TopLeftOutsideCorner:
        resizeAnchor = rect.bottomRight();
        break;
    case TopRightOutsideCorner:
        resizeAnchor = rect.bottomLeft();
        break;
    case BottomRightOutsideCorner:
        resizeAnchor = rect.topLeft();
        break;
    default: // BottomLeftOutsideCorner
        resizeAnchor = rect.topRight();
        break;
    }
}

void CsiItem::resize(QPointF grabbed)
{
    if (isEdge(selectedGrabber)) {
        const QPointF to = parentItem() ? parentItem()->mapFromScene(grabbed) : grabbed;
        const qreal minimum = 16.0, maximum = 4096.0;
        switch (selectedGrabber) {
        case TopOutside:
            frameRect.setTop(qBound(frameRect.bottom() - maximum, to.y(), frameRect.bottom() - minimum));
            break;
        case BottomOutside:
            frameRect.setBottom(qBound(frameRect.top() + minimum, to.y(), frameRect.top() + maximum));
            break;
        case LeftOutside:
            frameRect.setLeft(qBound(frameRect.right() - maximum, to.x(), frameRect.right() - minimum));
            break;
        default: // RightOutside
            frameRect.setRight(qBound(frameRect.left() + minimum, to.x(), frameRect.left() + maximum));
            break;
        }
        if (!frame) {
            frame = new QGraphicsRectItem(parentItem());
            if (!parentItem())
                scene()->addItem(frame);
            QPen pen(Qt::black, 0/*cosmetic*/, Qt::DashLine);
            frame->setPen(pen);
            frame->setZValue(GRABBER_ZVALUE_DEFAULT);
        }
        frame->setRect(frameRect);
        sizeChanged = true;
        placeGrabbers();
        return;
    }

    const qreal w0 = resizeBaseSize.width();
    const qreal h0 = resizeBaseSize.height();
    if (w0 < 1.0 || h0 < 1.0)
        return;

    const QPointF p = parentItem() ? parentItem()->mapFromScene(grabbed) : grabbed;

    // follow the mouse in the dominant direction, keep the aspect ratio
    qreal scale = qMax(qAbs(p.x() - resizeAnchor.x()) / w0,
                       qAbs(p.y() - resizeAnchor.y()) / h0);
    scale = qBound(16.0 / qMin(w0, h0), scale, 20.0);

    const qreal w = w0 * scale;
    const qreal h = h0 * scale;
    QPointF topLeft;
    switch (selectedGrabber) {
    case TopLeftOutsideCorner:
        topLeft = resizeAnchor - QPointF(w, h);
        break;
    case TopRightOutsideCorner:
        topLeft = QPointF(resizeAnchor.x(), resizeAnchor.y() - h);
        break;
    case BottomRightOutsideCorner:
        topLeft = resizeAnchor;
        break;
    default: // BottomLeftOutsideCorner
        topLeft = QPointF(resizeAnchor.x() - w, resizeAnchor.y());
        break;
    }

    setTransform(QTransform::fromScale(scale, scale));
    setPos(topLeft - boundingRect().topLeft() * scale);
    oldScale    = scale;
    sizeChanged = true;
    placeGrabbers();
}

/*
 * Set the offset of the placement so that the image with a new size is at this place. Only the difference to the
 * previous place is used, because the layout adds margins that are not known here.
 */
void CsiItem::setPlace(const QRectF &from, const QRectF &to)
{
    PlacementData data = step->csiPlacement.placement.value();
    // the point of the image that the layout keeps if the size changes: 0 is the left or top edge, 1 the right or bottom one
    const PlacementEnc place = data.placement, justification = data.justification;
    const bool left = place == TopLeft || place == Left || place == BottomLeft, right  = place == TopRight   || place == Right  || place == BottomRight;
    const bool top  = place == TopLeft || place == Top  || place == TopRight,   bottom = place == BottomLeft || place == Bottom || place == BottomRight;
    qreal x, y;
    if (data.preposition == Inside) {
        x = left ? 0.0 : right  ? 1.0 : 0.5;
        y = top  ? 0.0 : bottom ? 1.0 : 0.5;
    } else {
        x = left ? 1.0 : right  || place == Center ? 0.0 : justification == Center ? 0.5 : justification == Right  ? 1.0 : 0.0;
        y = top  ? 1.0 : bottom || place == Center ? 0.0 : justification == Center ? 0.5 : justification == Bottom ? 1.0 : 0.0;
    }
    const QPointF move = to.topLeft() - from.topLeft() + QPointF((to.width() - from.width()) * x, (to.height() - from.height()) * y);
    data.offsets[XX] += float(move.x() / relativeToSize[XX]);
    data.offsets[YY] += float(move.y() / relativeToSize[YY]);
    step->csiPlacement.placement.setValue(data);
}

/* an edge was moved: show this area of the view */
void CsiItem::changeFrame()
{
    delete frame;
    frame = nullptr;

    const QRectF image = imageRect();
    const QRect  area  = frameRect.translated(-image.topLeft()).toAlignedRect();
    const QRect  old(QPoint(0, 0), pixmap().size());
    const int moved = qMax(qMax(qAbs(area.left() - old.left()), qAbs(area.right()  - old.right())),
                           qMax(qAbs(area.top()  - old.top()),  qAbs(area.bottom() - old.bottom())));
    const ViewSection section = ViewSection::ofArea(PartMarks::Projection::read(step->pngName),
                                                    ViewSection(step->csiStepMeta.viewSection.value()), area,
                                                    step->csiStepMeta.modelScale.value(),
                                                    resolutionType() == DPI ? resolution() : resolution() * 2.54f);
    if (moved < 2 || !section.isValid()) {
        placeGrabbers();
        return;
    }
    const QStringList values = section.values();

    beginMacro(QString("FrameCsi"));

    if (!(flags() & QGraphicsItem::ItemIsMovable)) {
        StepCamera::setView(this, nullptr, &values);
        endMacro();
        return;
    }

    // the other edges stay where they are on the page
    setPlace(image, QRectF(area).translated(image.topLeft()));
    updatePointers(area.topLeft());

    // a line that is added must not move the line of the other change
    const bool sectionFirst = StepCamera::hasSection(step) || step->csiPlacement.placement.here().modelName == "undefined";
    if (sectionFirst)
        StepCamera::setView(this, nullptr, &values);
    changePlacementOffset(step->topOfStep(),&step->csiPlacement.placement,CsiType);
    if (!sectionFirst)
        StepCamera::setView(this, nullptr, &values);

    endMacro();
}

void CsiItem::change()
{
    if (!sizeChanged || !step)
        return;
    sizeChanged = false;

    if (isEdge(selectedGrabber)) {
        changeFrame();
        return;
    }

    const qreal scale = oldScale;
    oldScale = 1.0;
    if (qAbs(scale - 1.0) < 0.01) {
        setTransform(QTransform());
        setPos(position);
        placeGrabbers();
        return;
    }

    beginMacro(QString("ResizeCsi"));

    // keep the resized assembly where it is on the page
    setPlace(QRectF(position + offset(), QSizeF(pixmap().size())), imageRect());

    updatePointers(QPoint(int(pos().x() - position.x()),
                          int(pos().y() - position.y())));

    // a line that is added must not move the line of the other change
    const bool newPlacementLine = step->csiPlacement.placement.here().modelName == "undefined";
    if (!newPlacementLine)
        changePlacementOffset(step->topOfStep(),&step->csiPlacement.placement,CsiType);

    // new size: model scale of this step
    FloatMeta scaleMeta = step->csiStepMeta.modelScale;
    scaleMeta.setValue(float(qreal(scaleMeta.value()) * scale));
    setMetaTopOf(step->topOfStep(),step->bottomOfStep(),&scaleMeta,1/*append*/,true/*local*/,false/*askLocal*/);

    if (newPlacementLine)
        changePlacementOffset(step->topOfStep(),&step->csiPlacement.placement,CsiType);

    endMacro();
}

void CsiItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
    QPen pen;
    pen.setColor(isHovered ? QColor(Preferences::sceneGuideColor) : Qt::black);
    pen.setWidth(0/*cosmetic*/);
    pen.setStyle(isHovered ? Qt::PenStyle(Preferences::sceneGuidesLine) : Qt::NoPen);
    painter->setPen(pen);
    painter->setBrush(Qt::transparent);
    painter->drawRect(this->boundingRect());
    if (!DetailImage::paint(painter,this))
        QGraphicsPixmapItem::paint(painter,option,widget);
}
