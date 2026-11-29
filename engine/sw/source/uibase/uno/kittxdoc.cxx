/* -*- Mode: C++; tab-width: 4; indent-tabs-mode: nil; c-basic-offset: 4 -*- */
/*
 * This file is part of the Collabora Office project.
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/.
 *
 * This file incorporates work covered by the following license notice:
 *
 *   Licensed to the Apache Software Foundation (ASF) under one or more
 *   contributor license agreements. See the NOTICE file distributed
 *   with this work for additional information regarding copyright
 *   ownership. The ASF licenses this file to you under the Apache
 *   License, Version 2.0 (the "License"); you may not use this file
 *   except in compliance with the License. You may obtain a copy of
 *   the License at http://www.apache.org/licenses/LICENSE-2.0 .
 */

#include <unotxdoc.hxx>

#include <map>
#include <utility>
#include <vector>

#include <com/sun/star/beans/XPropertyAccess.hpp>

#include <comphelper/diagnose_ex.hxx>
#include <comphelper/sequence.hxx>
#include <o3tl/string_view.hxx>
#include <tools/json_writer.hxx>
#include <tools/stream.hxx>
#include <tools/urlobj.hxx>
#include <xmloff/odffields.hxx>
#include <sfx2/kit/helper.hxx>
#include <sfx2/watermarkitem.hxx>

#include <hintids.hxx>
#include <swcrsr.hxx>

#include <IDocumentMarkAccess.hxx>
#include <IDocumentRedlineAccess.hxx>
#include <SwStyleNameMapper.hxx>
#include <cellatr.hxx>
#include <doc.hxx>
#include <docsh.hxx>
#include <charfmt.hxx>
#include <fmtcol.hxx>
#include <ftnidx.hxx>
#include <ftninfo.hxx>
#include <fmtftn.hxx>
#include <fmtrfmrk.hxx>
#include <ndarr.hxx>
#include <section.hxx>
#include <shellio.hxx>
#include <sortopt.hxx>
#include <swtable.hxx>
#include <tblsel.hxx>
#include <txtftn.hxx>
#include <swtypes.hxx>
#include <pam.hxx>
#include <swwait.hxx>
#include <unocrsr.hxx>
#include <unocrsrhelper.hxx>
#include <unobaseclass.hxx>
#include <swundo.hxx>
#include <IDocumentContentOperations.hxx>
#include <IDocumentUndoRedo.hxx>
#include <wrtsh.hxx>
#include <txtrfmrk.hxx>
#include <ndtxt.hxx>
#include <redline.hxx>
#include <unoredline.hxx>
#include <unoredlines.hxx>

#include <svl/numformat.hxx>
#include <svl/zforlist.hxx>
#include <svl/zformat.hxx>

#include <unoport.hxx>
#include <unoprnms.hxx>
#include <unocontentcontrol.hxx>
#include <rootfrm.hxx>
#include <pagefrm.hxx>
#include <com/sun/star/text/XTextContent.hpp>

#include <com/sun/star/text/XPageCursor.hpp>
#include <com/sun/star/text/XTextEmbeddedObjectsSupplier.hpp>
#include <com/sun/star/text/XTextViewCursorSupplier.hpp>
#include <com/sun/star/chart2/XInternalDataProvider.hpp>
#include <com/sun/star/chart2/XChartDocument.hpp>
#include <com/sun/star/chart/XChartDocument.hpp>
#include <com/sun/star/chart/XChartDataArray.hpp>
#include <com/sun/star/chart2/XTitle.hpp>
#include <com/sun/star/chart2/XTitled.hpp>
#include <com/sun/star/document/XDocumentProperties2.hpp>
#include <com/sun/star/document/XDocumentPropertiesSupplier.hpp>
#include <com/sun/star/document/XLinkTargetSupplier.hpp>
#include <com/sun/star/lang/XServiceInfo.hpp>
#include <com/sun/star/container/XNameAccess.hpp>

#include <sax/tools/converter.hxx>

using namespace ::com::sun::star;

namespace
{
// A helper class to make it easier to put UNO property values to JSON with a given name.
// Removes noise from code.
class PropertyExtractor
{
public:
    PropertyExtractor(const uno::Reference<beans::XPropertySet>& xProperties,
                      tools::JsonWriter& rWriter)
        : m_xProperties(xProperties)
        , m_rWriter(rWriter)
    {
    }

    template <typename T> void extract(const OUString& unoName, std::string_view jsonName)
    {
        if (T val; m_xProperties->getPropertyValue(unoName) >>= val)
        {
            if constexpr (std::is_same_v<T, util::DateTime>)
            {
                OUStringBuffer buf(32);
                sax::Converter::convertDateTime(buf, val, nullptr, true);
                m_rWriter.put(jsonName, buf.makeStringAndClear());
            }
            else
                m_rWriter.put(jsonName, val);
        }
    }

private:
    uno::Reference<beans::XPropertySet> m_xProperties;
    tools::JsonWriter& m_rWriter;
};

/// Implements getCommandValues(".uno:TextFormFields").
///
/// Parameters:
///
/// - type: e.g. ODF_UNHANDLED
/// - commandPrefix: field command prefix to not return all fieldmarks
void GetTextFormFields(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                       const std::map<OUString, OUString>& rArguments)
{
    OUString aType;
    OUString aCommandPrefix;
    {
        auto it = rArguments.find(u"type"_ustr);
        if (it != rArguments.end())
        {
            aType = it->second;
        }

        it = rArguments.find(u"commandPrefix"_ustr);
        if (it != rArguments.end())
        {
            aCommandPrefix = it->second;
        }
    }

    SwDoc* pDoc = pDocShell->GetDoc();
    IDocumentMarkAccess* pMarkAccess = pDoc->getIDocumentMarkAccess();
    auto aFields = rJsonWriter.startArray("fields");
    for (auto it = pMarkAccess->getFieldmarksBegin(); it != pMarkAccess->getFieldmarksEnd(); ++it)
    {
        sw::mark::Fieldmark* pFieldmark = *it;
        assert(pFieldmark);
        if (pFieldmark->GetFieldname() != aType)
        {
            continue;
        }

        auto itParam = pFieldmark->GetParameters()->find(ODF_CODE_PARAM);
        if (itParam == pFieldmark->GetParameters()->end())
        {
            continue;
        }

        OUString aCommand;
        itParam->second >>= aCommand;
        if (!aCommand.startsWith(aCommandPrefix))
        {
            continue;
        }

        auto aField = rJsonWriter.startStruct();
        rJsonWriter.put("type", aType);
        rJsonWriter.put("command", aCommand);
    }
}

/// Implements getCommandValues(".uno:TextFormField").
///
/// Parameters:
///
/// - type: e.g. ODF_UNHANDLED
/// - commandPrefix: field command prefix to not return all fieldmarks
void GetTextFormField(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                      const std::map<OUString, OUString>& rArguments)
{
    OUString aType;
    OUString aCommandPrefix;
    auto it = rArguments.find(u"type"_ustr);
    if (it != rArguments.end())
    {
        aType = it->second;
    }

    it = rArguments.find(u"commandPrefix"_ustr);
    if (it != rArguments.end())
    {
        aCommandPrefix = it->second;
    }

    IDocumentMarkAccess& rIDMA = *pDocShell->GetDoc()->getIDocumentMarkAccess();
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwPosition& rCursor = *pWrtShell->GetCursor()->GetPoint();
    sw::mark::Fieldmark* pFieldmark = rIDMA.getInnerFieldmarkFor(rCursor);
    auto typeNode = rJsonWriter.startNode("field");
    if (!pFieldmark)
    {
        return;
    }

    if (pFieldmark->GetFieldname() != aType)
    {
        return;
    }

    auto itParam = pFieldmark->GetParameters()->find(ODF_CODE_PARAM);
    if (itParam == pFieldmark->GetParameters()->end())
    {
        return;
    }

    OUString aCommand;
    itParam->second >>= aCommand;
    if (!aCommand.startsWith(aCommandPrefix))
    {
        return;
    }

    rJsonWriter.put("type", aType);
    rJsonWriter.put("command", aCommand);
}

/// Implements getCommandValues(".uno:SetDocumentProperties").
///
/// Parameters:
///
/// - namePrefix: field name prefix to not return all user-defined properties
void GetDocumentProperties(tools::JsonWriter& rJsonWriter, const SwDocShell* pDocShell,
                           const std::map<OUString, OUString>& rArguments)
{
    OUString aNamePrefix;
    auto it = rArguments.find(u"namePrefix"_ustr);
    if (it != rArguments.end())
    {
        aNamePrefix = it->second;
    }

    uno::Reference<document::XDocumentPropertiesSupplier> xDPS(pDocShell->GetModel(),
                                                               uno::UNO_QUERY);
    uno::Reference<document::XDocumentProperties> xDP = xDPS->getDocumentProperties();
    uno::Reference<beans::XPropertyAccess> xUDP(xDP->getUserDefinedProperties(), uno::UNO_QUERY);
    auto aUDPs = comphelper::sequenceToContainer<std::vector<beans::PropertyValue>>(
        xUDP->getPropertyValues());
    auto aProperties = rJsonWriter.startArray("userDefinedProperties");
    for (const auto& rUDP : aUDPs)
    {
        if (!rUDP.Name.startsWith(aNamePrefix))
        {
            continue;
        }

        if (rUDP.Value.getValueTypeClass() != cpo::uno::TypeClass_STRING)
        {
            continue;
        }

        OUString aValue;
        rUDP.Value >>= aValue;

        auto aProperty = rJsonWriter.startStruct();
        rJsonWriter.put("name", rUDP.Name);
        rJsonWriter.put("type", "string");
        rJsonWriter.put("value", aValue);
    }
}

/// Implements getCommandValues(".uno:Bookmarks").
///
/// Parameters:
///
/// - namePrefix: bookmark name prefix to not return all bookmarks
void GetBookmarks(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                  const std::map<OUString, OUString>& rArguments)
{
    OUString aNamePrefix;
    {
        auto it = rArguments.find(u"namePrefix"_ustr);
        if (it != rArguments.end())
        {
            aNamePrefix = it->second;
        }
    }

    IDocumentMarkAccess& rIDMA = *pDocShell->GetDoc()->getIDocumentMarkAccess();
    auto aBookmarks = rJsonWriter.startArray("bookmarks");
    for (auto it = rIDMA.getBookmarksBegin(); it != rIDMA.getBookmarksEnd(); ++it)
    {
        sw::mark::MarkBase* pMark = *it;
        if (!pMark->GetName().toString().startsWith(aNamePrefix))
        {
            continue;
        }

        auto aProperty = rJsonWriter.startStruct();
        rJsonWriter.put("name", pMark->GetName().toString());
    }
}

/// Implements getCommandValues(".uno:Bookmark").
///
/// Parameters:
///
/// - namePrefix: bookmark name prefix to not return all bookmarks
void GetBookmark(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                 const std::map<OUString, OUString>& rArguments)
{
    OUString aNamePrefix;
    {
        auto it = rArguments.find(u"namePrefix"_ustr);
        if (it != rArguments.end())
        {
            aNamePrefix = it->second;
        }
    }

    IDocumentMarkAccess& rIDMA = *pDocShell->GetDoc()->getIDocumentMarkAccess();
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwPosition& rCursor = *pWrtShell->GetCursor()->GetPoint();
    sw::mark::MarkBase* pBookmark = rIDMA.getOneInnermostBookmarkFor(rCursor);
    auto aBookmark = rJsonWriter.startNode("bookmark");
    if (!pBookmark)
    {
        return;
    }

    if (!pBookmark->GetName().toString().startsWith(aNamePrefix))
    {
        return;
    }

    rJsonWriter.put("name", pBookmark->GetName().toString());
}

/// Implements getCommandValues(".uno:Fields").
///
/// Parameters:
///
/// - typeName: field type condition to not return all fields
/// - namePrefix: field name prefix to not return all fields
void GetFields(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
               const std::map<OUString, OUString>& rArguments)
{
    OUString aTypeName;
    {
        auto it = rArguments.find(u"typeName"_ustr);
        if (it != rArguments.end())
        {
            aTypeName = it->second;
        }
    }
    // See SwFieldTypeFromString().
    if (aTypeName != "SetRef")
    {
        return;
    }

    OUString aNamePrefix;
    {
        auto it = rArguments.find(u"namePrefix"_ustr);
        if (it != rArguments.end())
        {
            aNamePrefix = it->second;
        }
    }

    SwDoc* pDoc = pDocShell->GetDoc();
    auto aBookmarks = rJsonWriter.startArray("setRefs");
    std::vector<const SwFormatRefMark*> aRefMarks;
    for (sal_uInt16 i = 0; i < pDoc->GetRefMarks(); ++i)
    {
        aRefMarks.push_back(pDoc->GetRefMark(i));
    }
    // Sort the refmarks based on their start position.
    std::sort(aRefMarks.begin(), aRefMarks.end(),
              [](const SwFormatRefMark* pMark1, const SwFormatRefMark* pMark2) -> bool {
                  const SwTextRefMark* pTextRefMark1 = pMark1->GetTextRefMark();
                  const SwTextRefMark* pTextRefMark2 = pMark2->GetTextRefMark();
                  SwPosition aPos1(pTextRefMark1->GetTextNode(), pTextRefMark1->GetStart());
                  SwPosition aPos2(pTextRefMark2->GetTextNode(), pTextRefMark2->GetStart());
                  return aPos1 < aPos2;
              });

    for (const auto& pRefMark : aRefMarks)
    {
        if (!pRefMark->GetRefName().toString().startsWith(aNamePrefix))
        {
            continue;
        }

        auto aProperty = rJsonWriter.startStruct();
        rJsonWriter.put("name", pRefMark->GetRefName().toString());
    }
}

/// Implements getCommandValues(".uno:Layout").
void GetLayout(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell)
{
    rJsonWriter.put("commandName", ".uno:Layout");
    auto aCommandValues = rJsonWriter.startNode("commandValues");
    auto aPages = rJsonWriter.startArray("pages");
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwRootFrame* pLayout = pWrtShell->GetLayout();
    for (SwFrame* pFrame = pLayout->GetLower(); pFrame; pFrame = pFrame->GetNext())
    {
        auto pPage = pFrame->DynCastPageFrame();
        auto aPage = rJsonWriter.startStruct();
        rJsonWriter.put("isInvalidContent", pPage->IsInvalidContent());
    }
}

/// Implements getCommandValues(".uno:Field").
///
/// Parameters:
///
/// - typeName: field type condition to not return all fields
/// - namePrefix: field name prefix to not return all fields
void GetField(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
              const std::map<OUString, OUString>& rArguments)
{
    OUString aTypeName;
    {
        auto it = rArguments.find(u"typeName"_ustr);
        if (it != rArguments.end())
        {
            aTypeName = it->second;
        }
    }
    // See SwFieldTypeFromString().
    if (aTypeName != "SetRef")
    {
        return;
    }

    OUString aNamePrefix;
    {
        auto it = rArguments.find(u"namePrefix"_ustr);
        if (it != rArguments.end())
        {
            aNamePrefix = it->second;
        }
    }

    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwPosition& rCursor = *pWrtShell->GetCursor()->GetPoint();
    SwTextNode* pTextNode = rCursor.GetNode().GetTextNode();
    std::vector<SwTextAttr*> aAttrs
        = pTextNode->GetTextAttrsAt(rCursor.GetContentIndex(), RES_TXTATR_REFMARK);
    auto aRefmark = rJsonWriter.startNode("setRef");
    if (aAttrs.empty())
    {
        return;
    }

    const SwFormatRefMark& rRefmark = aAttrs[0]->GetRefMark();
    if (!rRefmark.GetRefName().toString().startsWith(aNamePrefix))
    {
        return;
    }

    rJsonWriter.put("name", rRefmark.GetRefName().toString());
}

/// Implements getCommandValues(".uno:ExtractDocumentStructures") for content controls
void GetDocStructureContentControls(tools::JsonWriter& rJsonWriter, const SwDocShell* pDocShell)
{
    uno::Reference<container::XIndexAccess> xContentControls
        = pDocShell->GetBaseModel()->getContentControls();
    if (!xContentControls)
        return;

    int iCCcount = xContentControls->getCount();

    for (int i = 0; i < iCCcount; ++i)
    {
        OString aNodeName("ContentControls.ByIndex."_ostr + OString::number(i));
        auto ContentControlNode = rJsonWriter.startNode(aNodeName);

        uno::Reference<text::XTextContent> xContentControl;

        xContentControls->getByIndex(i) >>= xContentControl;

        uno::Reference<text::XText> xContentControlText(xContentControl, uno::UNO_QUERY);
        uno::Reference<beans::XPropertySet> xContentControlProps(xContentControl, uno::UNO_QUERY);

        sal_Int32 iID = -1;
        xContentControlProps->getPropertyValue(UNO_NAME_ID) >>= iID;
        rJsonWriter.put("id", iID);

        OUString aTag;
        xContentControlProps->getPropertyValue(UNO_NAME_TAG) >>= aTag;
        rJsonWriter.put("tag", aTag);

        OUString aAlias;
        xContentControlProps->getPropertyValue(UNO_NAME_ALIAS) >>= aAlias;
        rJsonWriter.put("alias", aAlias);

        sal_Int32 iType(0);
        xContentControlProps->getPropertyValue(UNO_NAME_CONTENT_CONTROL_TYPE) >>= iType;
        SwContentControlType aType = static_cast<SwContentControlType>(iType);

        bool bShowingPlaceHolder = false;
        xContentControlProps->getPropertyValue(UNO_NAME_SHOWING_PLACE_HOLDER)
            >>= bShowingPlaceHolder;
        OUString aContent;
        if (!bShowingPlaceHolder)
        {
            aContent = xContentControlText->getString();
        }
        rJsonWriter.put("content", aContent);

        switch (aType)
        {
            case SwContentControlType::RICH_TEXT:
            {
                rJsonWriter.put("type", "rich-text");
            }
            break;
            case SwContentControlType::CHECKBOX:
            {
                rJsonWriter.put("type", "checkbox");
                bool bchecked = false;
                xContentControlProps->getPropertyValue(UNO_NAME_CHECKED) >>= bchecked;
                rJsonWriter.put(UNO_NAME_CHECKED, OUString::boolean(bchecked));
            }
            break;
            case SwContentControlType::DROP_DOWN_LIST:
            {
                rJsonWriter.put("type", "drop-down-list");
                // we could list its elements if we want
            }
            break;
            case SwContentControlType::PICTURE:
            {
                rJsonWriter.put("type", "picture");
            }
            break;
            case SwContentControlType::DATE:
            {
                rJsonWriter.put("type", "date");
                OUString aDateFormat;
                xContentControlProps->getPropertyValue(UNO_NAME_DATE_FORMAT) >>= aDateFormat;
                rJsonWriter.put(UNO_NAME_DATE_FORMAT, aDateFormat);
                OUString aDateLanguage;
                xContentControlProps->getPropertyValue(UNO_NAME_DATE_LANGUAGE) >>= aDateLanguage;
                rJsonWriter.put(UNO_NAME_DATE_LANGUAGE, aDateLanguage);
                OUString aCurrentDate;
                xContentControlProps->getPropertyValue(UNO_NAME_CURRENT_DATE) >>= aCurrentDate;
                rJsonWriter.put(UNO_NAME_CURRENT_DATE, aCurrentDate);
            }
            break;
            case SwContentControlType::PLAIN_TEXT:
            {
                rJsonWriter.put("type", "plain-text");
            }
            break;
            case SwContentControlType::COMBO_BOX:
            {
                rJsonWriter.put("type", "combo-box");
                // we could list its elements if we want
            }
            break;
            default:
                //it should never happen
                rJsonWriter.put("type", "no type?");
        }
    }
}

/// Implements getCommandValues(".uno:ExtractDocumentStructures") for charts
void GetDocStructureCharts(tools::JsonWriter& rJsonWriter, const SwDocShell* pDocShell)
{
    uno::Reference<container::XIndexAccess> xEmbeddeds(
        pDocShell->GetBaseModel()->getEmbeddedObjects(), uno::UNO_QUERY);
    if (!xEmbeddeds)
        return;

    sal_Int32 nEOcount = xEmbeddeds->getCount();

    for (int i = 0; i < nEOcount; ++i)
    {
        uno::Reference<beans::XPropertySet> xShapeProps(xEmbeddeds->getByIndex(i), uno::UNO_QUERY);
        if (!xShapeProps.is())
            continue;

        uno::Reference<frame::XModel> xDocModel;
        xShapeProps->getPropertyValue(u"Model"_ustr) >>= xDocModel;
        if (!xDocModel.is())
            continue;

        uno::Reference<chart2::XChartDocument> xChartDoc(xDocModel, uno::UNO_QUERY);
        if (!xChartDoc.is())
            continue;

        uno::Reference<chart2::data::XDataProvider> xDataProvider(xChartDoc->getDataProvider());
        if (!xDataProvider.is())
            continue;

        uno::Reference<chart::XChartDataArray> xDataArray(xChartDoc->getDataProvider(),
                                                          uno::UNO_QUERY);
        if (!xDataArray.is())
            continue;

        uno::Reference<chart2::XDiagram> xDiagram = xChartDoc->getFirstDiagram();
        if (!xDiagram.is())
            continue;

        //we have the chart Data now, we can start to extract it
        OString aNodeName("Charts.ByEmbedIndex."_ostr + OString::number(i));
        auto aChartNode = rJsonWriter.startNode(aNodeName);

        //get the object name
        uno::Reference<container::XNamed> xNamedShape(xEmbeddeds->getByIndex(i), uno::UNO_QUERY);
        if (xNamedShape.is())
        {
            OUString aName;
            aName = xNamedShape->getName();
            rJsonWriter.put("name", aName);
        }

        //get the chart title, if there is one
        uno::Reference<chart2::XTitled> xTitled(xChartDoc, uno::UNO_QUERY_THROW);
        if (xTitled.is())
        {
            uno::Reference<chart2::XTitle> xTitle = xTitled->getTitleObject();
            if (xTitle.is())
            {
                OUStringBuffer aTitle;
                const cpo::uno::Sequence<uno::Reference<chart2::XFormattedString>> aFSSeq
                    = xTitle->getText();
                for (auto const& fs : aFSSeq)
                    aTitle.append(fs->getString());
                rJsonWriter.put("title", aTitle.toString());
            }
        }

        //get the chart subtitle, if there is one
        uno::Reference<chart2::XTitled> xSubTitled(xDiagram, uno::UNO_QUERY_THROW);
        if (xSubTitled.is())
        {
            uno::Reference<chart2::XTitle> xSubTitle = xSubTitled->getTitleObject();
            if (xSubTitle.is())
            {
                OUStringBuffer aSubTitle;
                const cpo::uno::Sequence<uno::Reference<chart2::XFormattedString>> aFSSeq
                    = xSubTitle->getText();
                for (auto const& fs : aFSSeq)
                    aSubTitle.append(fs->getString());
                rJsonWriter.put("subtitle", aSubTitle.makeStringAndClear());
            }
        }

        {
            cpo::uno::Sequence<OUString> aRowDesc = xDataArray->getRowDescriptions();
            auto aRowDescNode = rJsonWriter.startArray("RowDescriptions");
            for (int j = 0; j < aRowDesc.getLength(); j++)
            {
                rJsonWriter.putSimpleValue(aRowDesc[j]);
            }
        }
        {
            cpo::uno::Sequence<OUString> aColDesc = xDataArray->getColumnDescriptions();
            auto aColDescNode = rJsonWriter.startArray("ColumnDescriptions");
            for (int j = 0; j < aColDesc.getLength(); j++)
            {
                rJsonWriter.putSimpleValue(aColDesc[j]);
            }
        }
        {
            cpo::uno::Sequence<cpo::uno::Sequence<double>> aData = xDataArray->getData();
            auto aDataValuesNode = rJsonWriter.startArray("DataValues");
            for (int j = 0; j < aData.getLength(); j++)
            {
                auto aRowNode = rJsonWriter.startAnonArray();
                for (int k = 0; k < aData[j].getLength(); k++)
                {
                    rJsonWriter.putSimpleValue(OUString::number(aData[j][k]));
                }
            }
        }
    }
}

/// Implements getCommandValues(".uno:ExtractDocumentStructures") for document properties
void GetDocStructureDocProps(tools::JsonWriter& rJsonWriter, const SwDocShell* pDocShell)
{
    uno::Reference<document::XDocumentProperties2> xDocProps(
        pDocShell->GetBaseModel()->getDocumentProperties(), uno::UNO_QUERY);
    if (!xDocProps.is())
        return;

    auto aDocPropsNode = rJsonWriter.startNode("DocumentProperties");

    // StringBuffer for converting DateTimes to String
    OUStringBuffer aDateBuf(32);

    //Properties from XDocumentProperties
    OUString aAuthor = xDocProps->getAuthor();
    rJsonWriter.put("Author", aAuthor);

    OUString aGenerator = xDocProps->getGenerator();
    rJsonWriter.put("Generator", aGenerator);

    util::DateTime aCreationDate = xDocProps->getCreationDate();
    sax::Converter::convertDateTime(aDateBuf, aCreationDate, nullptr, true);
    rJsonWriter.put("CreationDate", aDateBuf.makeStringAndClear());

    OUString aTitle = xDocProps->getTitle();
    rJsonWriter.put("Title", aTitle);

    OUString aSubject = xDocProps->getSubject();
    rJsonWriter.put("Subject", aSubject);

    OUString aDescription = xDocProps->getDescription();
    rJsonWriter.put("Description", aDescription);

    cpo::uno::Sequence<OUString> aKeywords = xDocProps->getKeywords();
    {
        auto aKeywordsNode = rJsonWriter.startArray("Keywords");
        for (int i = 0; i < aKeywords.getLength(); i++)
        {
            rJsonWriter.putSimpleValue(aKeywords[i]);
        }
    }

    lang::Locale aLanguage = xDocProps->getLanguage();
    OUString aLanguageStr(LanguageTag::convertToBcp47(aLanguage, false));
    rJsonWriter.put("Language", aLanguageStr);

    OUString aModifiedBy = xDocProps->getModifiedBy();
    rJsonWriter.put("ModifiedBy", aModifiedBy);

    util::DateTime aModificationDate = xDocProps->getModificationDate();
    sax::Converter::convertDateTime(aDateBuf, aModificationDate, nullptr, true);
    rJsonWriter.put("ModificationDate", aDateBuf.makeStringAndClear());

    OUString aPrintedBy = xDocProps->getPrintedBy();
    rJsonWriter.put("PrintedBy", aPrintedBy);

    util::DateTime aPrintDate = xDocProps->getPrintDate();
    sax::Converter::convertDateTime(aDateBuf, aPrintDate, nullptr, true);
    rJsonWriter.put("PrintDate", aDateBuf.makeStringAndClear());

    OUString aTemplateName = xDocProps->getTemplateName();
    rJsonWriter.put("TemplateName", aTemplateName);

    OUString aTemplateURL = xDocProps->getTemplateURL();
    rJsonWriter.put("TemplateURL", aTemplateURL);

    util::DateTime aTemplateDate = xDocProps->getTemplateDate();
    sax::Converter::convertDateTime(aDateBuf, aTemplateDate, nullptr, true);
    rJsonWriter.put("TemplateDate", aDateBuf.makeStringAndClear());

    OUString aAutoloadURL = xDocProps->getAutoloadURL();
    rJsonWriter.put("AutoloadURL", aAutoloadURL);

    sal_Int32 aAutoloadSecs = xDocProps->getAutoloadSecs();
    rJsonWriter.put("AutoloadSecs", aAutoloadSecs);

    OUString aDefaultTarget = xDocProps->getDefaultTarget();
    rJsonWriter.put("DefaultTarget", aDefaultTarget);

    cpo::uno::Sequence<beans::NamedValue> aDocumentStatistics = xDocProps->getDocumentStatistics();
    {
        auto aDocumentStatisticsNode = rJsonWriter.startNode("DocumentStatistics");
        for (int i = 0; i < aDocumentStatistics.getLength(); i++)
        {
            // Todo check: do all stats are integer numbers?
            sal_Int32 nValue = 0;
            aDocumentStatistics[i].Value >>= nValue;
            std::string aStr(OUStringToOString(aDocumentStatistics[i].Name, RTL_TEXTENCODING_UTF8));
            rJsonWriter.put(aStr, nValue);
        }
    }

    sal_Int16 aEditingCycles = xDocProps->getEditingCycles();
    rJsonWriter.put("EditingCycles", aEditingCycles);

    sal_Int32 aEditingDuration = xDocProps->getEditingDuration();
    rJsonWriter.put("EditingDuration", aEditingDuration);

    //Properties from XDocumentProperties2
    cpo::uno::Sequence<OUString> aContributor = xDocProps->getContributor();
    {
        auto aContributorNode = rJsonWriter.startArray("Contributor");
        for (int i = 0; i < aContributor.getLength(); i++)
        {
            rJsonWriter.putSimpleValue(aContributor[i]);
        }
    }

    OUString aCoverage = xDocProps->getCoverage();
    rJsonWriter.put("Coverage", aCoverage);

    OUString aIdentifier = xDocProps->getIdentifier();
    rJsonWriter.put("Identifier", aIdentifier);

    cpo::uno::Sequence<OUString> aPublisher = xDocProps->getPublisher();
    {
        auto aPublisherNode = rJsonWriter.startArray("Publisher");
        for (int i = 0; i < aPublisher.getLength(); i++)
        {
            rJsonWriter.putSimpleValue(aPublisher[i]);
        }
    }

    cpo::uno::Sequence<OUString> aRelation = xDocProps->getRelation();
    {
        auto aRelationNode = rJsonWriter.startArray("Relation");
        for (int i = 0; i < aRelation.getLength(); i++)
        {
            rJsonWriter.putSimpleValue(aRelation[i]);
        }
    }

    OUString aRights = xDocProps->getRights();
    rJsonWriter.put("Rights", aRights);

    OUString aSource = xDocProps->getSource();
    rJsonWriter.put("Source", aSource);

    OUString aType = xDocProps->getType();
    rJsonWriter.put("Type", aType);

    // PropertySet -> JSON
    css::uno::Reference<css::beans::XPropertyContainer> aUserDefinedProperties
        = xDocProps->getUserDefinedProperties();
    uno::Reference<beans::XPropertySet> aUserDefinedPropertySet(aUserDefinedProperties,
                                                                uno::UNO_QUERY);
    if (aUserDefinedPropertySet.is())
    {
        auto aRelationNode = rJsonWriter.startNode("UserDefinedProperties");
        const cpo::uno::Sequence<beans::Property> aProperties
            = aUserDefinedPropertySet->getPropertySetInfo()->getProperties();
        for (const beans::Property& rProperty : aProperties)
        {
            const OUString& rKey = rProperty.Name;
            auto aNode = rJsonWriter.startNode(OUStringToOString(rKey, RTL_TEXTENCODING_UTF8));
            cpo::uno::Any aValue = aUserDefinedPropertySet->getPropertyValue(rKey);

            OUString aAnyType = aValue.getValueTypeName();
            rJsonWriter.put("type", aAnyType);

            if (aAnyType == "boolean")
                rJsonWriter.put("value", aValue.get<bool>());
            else if (aAnyType == "double")
                rJsonWriter.put("value", aValue.get<double>());
            else if (aAnyType == "float")
                rJsonWriter.put("value", aValue.get<float>());
            else if (aAnyType == "long")
                rJsonWriter.put("value", aValue.get<sal_Int32>());
            else if (aAnyType == "short")
                rJsonWriter.put("value", aValue.get<sal_Int16>());
            else if (aValue.has<OUString>())
                rJsonWriter.put("value", aValue.get<OUString>());
            else if (aValue.has<sal_uInt64>())
                rJsonWriter.put("value", aValue.get<sal_Int64>());
            else
            {
                // Todo: some more types should be supported..
                // AddProperty allow these 13 types:
                // "com.sun.star.util.Date", "DateTime", "DateTimeWithTimezone",
                // "DateWithTimezone", "Duration", "Time"
                // typelib_TypeClass_BOOLEAN, typelib_TypeClass_DOUBLE, typelib_TypeClass_FLOAT
                // typelib_TypeClass_HYPER, typelib_TypeClass_LONG, typelib_TypeClass_SHORT,
                // typelib_TypeClass_STRING
            }
        }
    }
}

// This class temporarily hides / shows redlines in the document, based on timestamp: when a redline
// is newer than the date, it is "hidden" (the text looks as if that redline were rejected); and
// otherwise the redline is "shown" (the text looks as if the redline is accepted). This allows to
// obtain textBefore / textAfter context attributes for a given redline as it was when the redline
// was created. The state of redlines is restored to original in dtor.
class HideNewerShowOlder
{
public:
    HideNewerShowOlder(DateTime limit, const SwRedlineTable& rTable)
        : m_rTable(rTable)
        , m_aRedlineShowStateRestore(collectRestoreData(m_rTable))
    {
        for (auto pRedline : m_rTable)
        {
            const auto& data = pRedline->GetRedlineData();
            if (data.GetType() != RedlineType::Insert && data.GetType() != RedlineType::Delete)
                continue;
            bool hide;
            if (limit < data.GetTimeStamp())
                hide = data.GetType() == RedlineType::Insert;
            else // not later
                hide = data.GetType() == RedlineType::Delete;

            if (hide)
                Hide(pRedline, m_rTable);
            else
                Show(pRedline, m_rTable);
        }
    }
    void ImplDestroy()
    {
        // I assume, that only the redlines explicitly handled in ctor would change their visible
        // state; so here, only Insert / Delete redlines will be handled.
        for (auto[pRedline, visible] : m_aRedlineShowStateRestore)
        {
            if (visible)
                Show(pRedline, m_rTable);
            else
                Hide(pRedline, m_rTable);
        }
    }
    ~HideNewerShowOlder() { suppress_fun_call_w_exception(ImplDestroy()); }

private:
    static std::unordered_map<SwRangeRedline*, bool>
    collectRestoreData(const SwRedlineTable& rTable)
    {
        std::unordered_map<SwRangeRedline*, bool> aRedlineShowStateRestore;
        for (auto pRedline : rTable)
            aRedlineShowStateRestore[pRedline] = pRedline->IsVisible();
        return aRedlineShowStateRestore;
    }
    static void Show(SwRangeRedline* pRedline, const SwRedlineTable& rTable)
    {
        if (pRedline->IsVisible())
            return;
        switch (pRedline->GetType())
        {
            case RedlineType::Insert:
            case RedlineType::Delete:
                pRedline->Show(0, rTable.GetPos(pRedline), true);
                pRedline->Show(1, rTable.GetPos(pRedline), true);
                break;
            default:
                assert(!"Trying to show a redline that is not expected to change visibility here");
        }
    }
    static void Hide(SwRangeRedline* pRedline, const SwRedlineTable& rTable)
    {
        if (!pRedline->IsVisible())
            return;
        switch (pRedline->GetType())
        {
            case RedlineType::Insert:
                pRedline->ShowOriginal(0, rTable.GetPos(pRedline));
                pRedline->ShowOriginal(1, rTable.GetPos(pRedline));
                break;
            case RedlineType::Delete:
                pRedline->Hide(0, rTable.GetPos(pRedline));
                pRedline->Hide(1, rTable.GetPos(pRedline));
                break;
            default:
                assert(!"Trying to hide a redline that is not expected to change visibility here");
        }
    }

    const SwRedlineTable& m_rTable;
    std::unordered_map<SwRangeRedline*, bool> m_aRedlineShowStateRestore;
};

/// Implements getCommandValues(".uno:ExtractDocumentStructures") for redlines
void GetDocStructureTrackChanges(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                                 std::u16string_view filterArguments)
{
    // filter arguments are separated from the filter name by comma, and are name:value pairs
    // separated by commas
    if (!filterArguments.empty() && !filterArguments.starts_with(u","))
        return; // not a correct filter
    sal_Int16 nContextLen = 200;
    bool bPageNumbers = false;
    for (size_t paramPos = 1; paramPos < filterArguments.size();)
    {
        std::u16string_view param = o3tl::getToken(filterArguments, u',', paramPos);
        sal_Int32 nIndex = 0;
        std::u16string_view token = o3tl::trim(o3tl::getToken(param, 0, u':', nIndex));
        std::u16string_view value
            = nIndex > 0 ? o3tl::trim(param.substr(nIndex)) : std::u16string_view{};
        if (token == u"contextLen")
        {
            if (!value.empty())
                nContextLen = o3tl::toInt32(value);
        }
        else if (token == u"startPageNumber")
        {
            bPageNumbers = value == u"true";
        }
        // else unknown filter argument (maybe from a newer API?) - ignore
    }

    SwDoc& rDoc = *pDocShell->GetDoc();
    const SwRedlineTable& rTable = rDoc.getIDocumentRedlineAccess().GetRedlineTable();
    uno::Reference<text::XTextCursor> xTextViewCursor;
    uno::Reference<text::XPageCursor> xTextPageCursor;
    if (bPageNumbers)
    {
        if (auto xSupplier = pDocShell->GetController().query<text::XTextViewCursorSupplier>())
        {
            xTextViewCursor.set(xSupplier->getViewCursor());
            xTextPageCursor.set(xTextViewCursor, uno::UNO_QUERY);
        }
    }

    for (size_t i = 0; i < rTable.size(); ++i)
    {
        rtl::Reference<SwXRedline> pSwXRedline(new SwXRedline(*rTable[i]));

        auto TrackChangesNode
            = rJsonWriter.startNode(Concat2View("TrackChanges.ByIndex." + OString::number(i)));

        PropertyExtractor extractor{ pSwXRedline, rJsonWriter };

        extractor.extract<OUString>(UNO_NAME_REDLINE_TYPE, "type");
        extractor.extract<css::util::DateTime>(UNO_NAME_REDLINE_DATE_TIME, "dateTime");
        extractor.extract<OUString>(UNO_NAME_REDLINE_AUTHOR, "author");
        extractor.extract<OUString>(UNO_NAME_REDLINE_DESCRIPTION, "description");
        extractor.extract<OUString>(UNO_NAME_REDLINE_COMMENT, "comment");

        {
            // Set the text into a state according to current redline's timestamp: all older changes
            // are shows as if accepted, all newer are shown as if rejected.
            HideNewerShowOlder prepare(pSwXRedline->GetRedline()->GetTimeStamp(), rTable);
            auto xStart = pSwXRedline->getPropertyValue(UNO_NAME_REDLINE_START)
                              .query<css::text::XTextRange>();
            if (xStart && !xStart->getText())
                xStart.clear();
            auto xEnd = pSwXRedline->getPropertyValue(UNO_NAME_REDLINE_END)
                            .query<css::text::XTextRange>();
            if (xEnd && !xEnd->getText())
                xEnd.clear();
            if (xStart)
            {
                auto xCursor = xStart->getText()->createTextCursorByRange(xStart);
                xCursor->goLeft(nContextLen, /*bExpand*/ true);
                if (xTextPageCursor)
                {
                    try
                    {
                        xTextViewCursor->gotoRange(xStart, false);
                        rJsonWriter.put("startPageNumber", xTextPageCursor->getPage());
                    }
                    catch (const uno::Exception&)
                    {
                        DBG_UNHANDLED_EXCEPTION("sw.ui");
                    }
                }
                rJsonWriter.put("textBefore", xCursor->getString());
            }
            if (xEnd)
            {
                auto xCursor = xEnd->getText()->createTextCursorByRange(xEnd);
                xCursor->goRight(nContextLen, /*bExpand*/ true);
                rJsonWriter.put("textAfter", xCursor->getString());
            }
            OUString changeText;
            if (xStart && xEnd)
            {
                // Read the added / formatted text from the main XText
                auto xCursor = xStart->getText()->createTextCursorByRange(xStart);
                xCursor->gotoRange(xEnd, /*bExpand*/ true);
                changeText = xCursor->getString();
            }
            if (changeText.isEmpty())
            {
                // It is unlikely that we get here: the change text will be obtained above,
                // even for deletion change
                if (auto xRedlineText = pSwXRedline->getPropertyValue(UNO_NAME_REDLINE_TEXT)
                                            .query<css::text::XText>())
                    changeText = xRedlineText->getString();
            }
            rJsonWriter.put("textChanged", changeText); // write unconditionally
        }
        // UNO_NAME_REDLINE_IDENTIFIER: OUString (the value of a pointer, not persistent)
        // UNO_NAME_REDLINE_MOVED_ID: sal_uInt32; 0 == not moved, 1 == moved, but don't have its pair, 2+ == unique ID
        // UNO_NAME_REDLINE_SUCCESSOR_DATA: cpo::uno::Sequence<beans::PropertyValue>
        // UNO_NAME_IS_IN_HEADER_FOOTER: bool
        // UNO_NAME_MERGE_LAST_PARA: bool
    }
}

/// Resolves a heading subtree to a node range: the heading whose canonical
/// link-target name matches rName, plus every following node up to the next
/// heading of the same or a higher outline level (mirrors
/// SwCursorShell::MakeOutlineSel with children). The canonical name is built
/// by SwGetOutlineLinkName - the same string the XLinkTargetSupplier emits
/// through extract_link_targets - so a target identifier the model received
/// round-trips exactly, including chapter numbering and layout-rendered prefix
/// or trailing fields.
bool FindOutlineScope(SwDoc& rDoc, std::u16string_view rName, SwNodeOffset& rStart,
                      SwNodeOffset& rEnd)
{
    const SwOutlineNodes& rOutlNds = rDoc.GetNodes().GetOutLineNds();
    for (SwOutlineNodes::size_type i = 0; i < rOutlNds.size(); ++i)
    {
        if (SwGetOutlineLinkName(i, &rDoc) != rName)
            continue;

        const SwTextNode* pTextNd = rOutlNds[i]->GetTextNode();
        if (!pTextNd)
            continue;

        rStart = rOutlNds[i]->GetIndex();
        const int nLevel = pTextNd->GetAttrOutlineLevel() - 1;
        SwOutlineNodes::size_type nEnd = i + 1;
        for (; nEnd < rOutlNds.size(); ++nEnd)
        {
            const SwTextNode* pNext = rOutlNds[nEnd]->GetTextNode();
            if (pNext && pNext->GetAttrOutlineLevel() - 1 <= nLevel)
                break;
        }
        rEnd = (nEnd < rOutlNds.size()) ? rOutlNds[nEnd]->GetIndex()
                                        : rDoc.GetNodes().GetEndOfContent().GetIndex();
        return true;
    }
    return false;
}

/// Resolves a named text section to its node range.
bool FindSectionScope(SwDoc& rDoc, std::u16string_view rName, SwNodeOffset& rStart,
                      SwNodeOffset& rEnd)
{
    for (const SwSectionFormat* pFormat : rDoc.GetSections())
    {
        const SwSection* pSect = pFormat->GetSection();
        if (!pSect || pSect->GetSectionName().toString() != rName)
            continue;
        const SwSectionNode* pSectNd = pFormat->GetSectionNode();
        if (!pSectNd)
            return false;
        rStart = pSectNd->GetIndex();
        rEnd = pSectNd->EndOfSectionIndex();
        return true;
    }
    return false;
}

/// Walks the XLinkTargetSupplier name access and writes the same nested
/// category JSON shape that the disk-reload path produces in init.cxx's
/// extractLinks, so the model sees an identical structure whether the call
/// runs against a live document or a hidden read-only reload. Returns the number of
/// leaf entries written, which lets callers distinguish a document that has
/// navigation targets from one that has none.
sal_Int32 WriteLinkTargets(const uno::Reference<container::XNameAccess>& xLinks, bool bSubcontent,
                           tools::JsonWriter& rJsonWriter)
{
    if (!xLinks.is())
        return 0;
    sal_Int32 nLeaves = 0;
    for (const OUString& aLink : xLinks->getElementNames())
    {
        cpo::uno::Any aAny;
        try
        {
            aAny = xLinks->getByName(aLink);
        }
        catch (const uno::Exception&)
        {
            continue;
        }
        uno::Reference<beans::XPropertySet> xTarget;
        if (!(aAny >>= xTarget))
            continue;
        try
        {
            OUString aDisplayName;
            xTarget->getPropertyValue(u"LinkDisplayName"_ustr) >>= aDisplayName;
            if (bSubcontent)
            {
                // The live document expands Table of Contents paragraphs as
                // outline nodes whose rendered text carries the ToC layout's
                // tab separators ("N \tHeading\tPage"). These duplicate the
                // real headings the model already has and confuse the picker,
                // so skip them. Disk-reload extractRequest never saw these
                // because the hidden read-only load does not expand the ToC.
                // Genuine headings never contain a tab in their node text.
                if (aLink.indexOf(u'\t') >= 0)
                    continue;
                rJsonWriter.put(aDisplayName, aLink);
                ++nLeaves;
                continue;
            }
            uno::Reference<lang::XServiceInfo> xSI(xTarget, uno::UNO_QUERY_THROW);
            if (xSI->supportsService(u"com.sun.star.document.LinkTarget"_ustr))
            {
                rJsonWriter.put(aDisplayName, aLink);
                ++nLeaves;
                continue;
            }
            auto aNode
                = rJsonWriter.startNode(OUStringToOString(aDisplayName, RTL_TEXTENCODING_UTF8));
            uno::Reference<document::XLinkTargetSupplier> xLTS(xTarget, uno::UNO_QUERY);
            if (xLTS.is())
                nLeaves += WriteLinkTargets(xLTS->getLinks(), /*subcontent*/ true, rJsonWriter);
        }
        catch (...)
        {
            // a target with a missing display name or service info is skipped
        }
    }
    return nLeaves;
}

/// Implements getCommandValues(".uno:ExtractDocumentStructure?filter=text").
///
/// Exports the document body as markdown so the AI assistant can summarize or
/// answer questions about it. Reads the live document (the caller routes
/// filter=text to the in-memory doc, not the on-disk reload), so unsaved edits
/// are reflected. The result is capped and flags truncation.
///
/// When rTarget is set it names a single slice to read instead of the whole
/// body. It is one of the values from extract_link_targets, in the form
/// "name|type": type "outline" reads that heading's section, "region" reads a
/// named text section. This lets a follow-up read one slice rather than the
/// whole body.
void GetDocStructureBodyText(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                             std::u16string_view rTarget)
{
    auto aNode = rJsonWriter.startNode("BodyText");
    rJsonWriter.put("format", "markdown");

    SwDoc* pDoc = pDocShell ? pDocShell->GetDoc() : nullptr;
    WriterRef xWrt;
    // NoImages: the AI text-extraction path discards image markup
    // anyway, and inline base64 graphics would otherwise blow past the
    // text budget on documents with embedded pictures.
    if (pDoc)
        GetMDWriter(u"NoImages", OUString(), xWrt);
    if (!pDoc || !xWrt.is())
    {
        rJsonWriter.put("text", "");
        rJsonWriter.put("truncated", false);
        return;
    }

    xWrt->SetShowProgress(false);

    // Resolve an optional scope so only one slice is exported.
    std::shared_ptr<SwUnoCursor> pScopePam;
    if (!rTarget.empty())
    {
        const size_t nSep = rTarget.rfind(u'|');
        const std::u16string_view aName
            = (nSep == std::u16string_view::npos) ? rTarget : rTarget.substr(0, nSep);
        const std::u16string_view aType = (nSep == std::u16string_view::npos)
                                              ? std::u16string_view()
                                              : rTarget.substr(nSep + 1);

        SwNodeOffset nStart(0), nEnd(0);
        const bool bFound = (aType == u"region") ? FindSectionScope(*pDoc, aName, nStart, nEnd)
                                                 : FindOutlineScope(*pDoc, aName, nStart, nEnd);
        if (!bFound)
        {
            rJsonWriter.put("truncated", false);
            rJsonWriter.put("error",
                            "Target not found in the document. Call extract_link_targets to list "
                            "valid targets, or omit target to read the whole body.");
            rJsonWriter.put("text", "");
            return;
        }
        pScopePam = Writer::NewUnoCursor(*pDoc, nStart, nEnd);
    }

    SvMemoryStream aStream;
    OUString aText;
    bool bTruncated = false;
    bool bWriteOk = false;
    if (pScopePam)
    {
        SwWriter aWrt(aStream, *pScopePam, /*bWriteAll*/ false);
        bWriteOk = !aWrt.Write(xWrt).IsError();
    }
    else
    {
        SwWriter aWrt(aStream, *pDoc);
        bWriteOk = !aWrt.Write(xWrt).IsError();
    }
    if (bWriteOk)
    {
        const sal_uInt64 nSize = aStream.TellEnd();
        aStream.Seek(0);
        const OString aRaw = read_uInt8s_ToOString(aStream, nSize);
        aText = OStringToOUString(aRaw, RTL_TEXTENCODING_UTF8);
        if (aText.getLength() > KitHelper::AIBodyTextMaxChars)
        {
            aText = aText.copy(0, KitHelper::AIBodyTextMaxChars);
            bTruncated = true;
        }
    }

    // Emit the status and an explicit instruction before the text, so the model
    // acts on it rather than overlooking a flag buried after a large body of
    // markdown. An export failure is flagged distinctly from an empty document.
    rJsonWriter.put("truncated", bTruncated);
    if (!bWriteOk)
    {
        rJsonWriter.put("error", "Failed to export the document text.");
        rJsonWriter.put("text", aText);
        return;
    }
    // A whole-body read that would truncate gets replaced with the live link
    // target list and a direct instruction. The model has no body to summarize
    // from in this branch, so the prior approach (returning the partial body
    // with a hint to ask the user) is removed: weak models ignored the hint
    // and summarized the truncated head anyway. With no text and an explicit
    // instruction, the model must show the link_targets to the user and wait
    // for a pick.
    // Scoped reads (rTarget set) keep their current shape and still report
    // truncation through the existing flag.
    if (bTruncated && rTarget.empty())
    {
        sal_Int32 nLeaves = 0;
        {
            auto aLinkNode = rJsonWriter.startNode("link_targets");
            rtl::Reference<SwXTextDocument> xDoc = pDocShell ? pDocShell->GetBaseModel() : nullptr;
            if (xDoc.is())
                nLeaves = WriteLinkTargets(xDoc->getLinks(), /*subcontent*/ false, rJsonWriter);
        }
        rJsonWriter.put(
            "instruction",
            nLeaves > 0 ? "Document is too large to read in full. Show the user the headings and "
                          "sections from link_targets and ask which one to summarize. Do not "
                          "guess - wait for the user's choice, then call this tool again with the "
                          "selected target."
                        : "Document is too large to read in full and has no headings or named "
                          "sections to scope the read by. Ask the user to select the relevant "
                          "text in the document and resend the request; the selection will be "
                          "delivered with the next message.");
        rJsonWriter.put("text", "");
        return;
    }
    rJsonWriter.put("text", aText);
}

/// Implements getCommandValues(".uno:ExtractDocumentStructures").
///
/// Parameters:
///
/// - filter: To filter what document structure types to extract
void GetDocStructure(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                     const std::map<OUString, OUString>& rArguments)
{
    auto commentsNode = rJsonWriter.startNode("DocStructure");

    OUString filter;
    if (auto it = rArguments.find(u"filter"_ustr); it != rArguments.end())
        filter = it->second;

    if (filter.isEmpty() || filter == "charts")
        GetDocStructureCharts(rJsonWriter, pDocShell);

    if (filter.isEmpty() || filter == "contentcontrol")
        GetDocStructureContentControls(rJsonWriter, pDocShell);

    if (filter.isEmpty() || filter == "docprops")
        GetDocStructureDocProps(rJsonWriter, pDocShell);

    if (std::u16string_view rest; filter.isEmpty() || filter.startsWith("trackchanges", &rest))
        GetDocStructureTrackChanges(rJsonWriter, pDocShell, o3tl::trim(rest));

    // Body text is only emitted on an explicit filter=text request, which the
    // caller routes to the live document. It is deliberately excluded from the
    // empty "extract everything" filter, which runs against the on-disk reload.
    // An optional ",target:name|type" sub-arg scopes the read to one slice.
    if (filter == "text" || filter.startsWith("text,"))
    {
        OUString target;
        if (const sal_Int32 nPos = filter.indexOf(u"target:"); nPos >= 0)
            target = filter.copy(nPos + 7);
        GetDocStructureBodyText(rJsonWriter, pDocShell, target);
    }
}

/// Implements getCommandValues(".uno:ExtractLinkTargets").
///
/// Enumerates link targets from the live document (headings, sections,
/// bookmarks, tables, frames, graphics, OLE objects, drawing objects),
/// producing the same JSON shape as the disk-reload extractRequest path in
/// init.cxx so callers can switch between the two without observing a
/// difference beyond unsaved-edit visibility. Used by the interactive
/// extractlinktargets handler in the kit and by GetDocStructureBodyText to
/// inline navigation targets when a whole-body read would overflow the
/// AIBodyTextMaxChars cap.
void GetExtractLinkTargets(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell)
{
    auto aNode = rJsonWriter.startNode("Targets");
    if (!pDocShell)
        return;
    rtl::Reference<SwXTextDocument> xDoc = pDocShell->GetBaseModel();
    if (!xDoc.is())
        return;
    WriteLinkTargets(xDoc->getLinks(), /*subcontent*/ false, rJsonWriter);
}

/// Implements getCommandValues(".uno:Sections").
///
/// Parameters:
///
/// - namePrefix: field name prefix to not return all sections
void GetSections(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                 const std::map<OUString, OUString>& rArguments)
{
    OUString aNamePrefix;
    {
        auto it = rArguments.find(u"namePrefix"_ustr);
        if (it != rArguments.end())
        {
            aNamePrefix = it->second;
        }
    }

    SwDoc* pDoc = pDocShell->GetDoc();
    auto aBookmarks = rJsonWriter.startArray("sections");
    for (const auto& pSection : pDoc->GetSections())
    {
        if (!pSection->GetName().toString().startsWith(aNamePrefix))
        {
            continue;
        }

        auto aProperty = rJsonWriter.startStruct();
        rJsonWriter.put("name", pSection->GetName().toString());
    }
}
}

bool SwXTextDocument::supportsCommand(std::u16string_view rCommand)
{
    static const std::initializer_list<std::u16string_view> vForward
        = { u"TextFormFields",
            u"TextFormField",
            u"SetDocumentProperties",
            u"Bookmarks",
            u"Fields",
            u"Sections",
            u"Bookmark",
            u"Field",
            u"Layout",
            u"ExtractDocumentStructure",
            u"ExtractLinkTargets" };

    return std::find(vForward.begin(), vForward.end(), rCommand) != vForward.end();
}

int SwXTextDocument::getEditMode()
{
    if (!m_pDocShell)
        return 0;

    SwViewShell* pViewShell = m_pDocShell->GetWrtShell();
    if (!pViewShell)
    {
        return 0;
    }

    SfxViewShell* pView = pViewShell->GetSfxViewShell();
    if (!pView)
    {
        return 0;
    }
    return pView->getEditMode();
}

void SwXTextDocument::setEditMode(int nEditMode)
{
    if (!m_pDocShell)
        return;

    auto eMode = static_cast<SwRedlineRenderMode>(nEditMode);
    SwViewShell* pViewShell = m_pDocShell->GetWrtShell();
    if (!pViewShell)
    {
        return;
    }

    SwViewOption aOpt(*pViewShell->GetViewOptions());
    if (eMode != aOpt.GetRedlineRenderMode())
    {
        aOpt.SetRedlineRenderMode(eMode);
        pViewShell->ApplyViewOptions(aOpt);
    }
}

OUString SwXTextDocument::getPartInfo(int /*nPart*/)
{
    tools::JsonWriter jsonWriter;
    jsonWriter.put("mode", getEditMode());
    jsonWriter.put("partHasComments", partHasComments() ? "true" : "false");
    return OUString::fromUtf8(jsonWriter.finishAndGetAsOString());
}

/// Which of the two footnote blocks a route is addressing.
///
/// The dialog is one window with two tabs, and the two blocks share
/// `SwEndNoteInfo`'s numbering format, start offset, prefix/suffix and three
/// style slots - only footnotes add a position, a separator and a counting
/// rule. So one route with a `kind` parameter covers both.
bool lcl_isEndNote(const std::map<OUString, OUString>& rArguments)
{
    auto it = rArguments.find(u"kind"_ustr);
    return it != rArguments.end() && it->second == u"endnote";
}

/// The index in `rIdxs` of the note the position is "in" - its anchor
/// character in the body text, or its text area - and `rIdxs.size()` when
/// the position is in neither. The two tests are the engine's own:
/// `SwEditShell::GetCurFootnote`'s anchor-char look-up, and
/// `SwCursor::GotoFootnoteAnchor`'s enclosing-start-node match.
static size_t lcl_noteIndexAtPosition(const SwFootnoteIdxs& rIdxs,
                                      const SwPosition& rPos)
{
    if (const SwTextNode* pTextNode = rPos.GetNode().GetTextNode())
    {
        if (SwTextAttr* pAttr = pTextNode->GetTextAttrForCharAt(
                rPos.GetContentIndex(), RES_TXTATR_FTN))
        {
            const SwTextFootnote* pFootnote = static_cast<SwTextFootnote*>(pAttr);
            for (size_t n = 0; n < rIdxs.size(); ++n)
                if (rIdxs[n] == pFootnote)
                    return n;
        }
    }
    if (const SwStartNode* pSttNd = rPos.GetNode().FindFootnoteStartNode())
    {
        for (size_t n = 0; n < rIdxs.size(); ++n)
            if (rIdxs[n]->GetStartNode()
                && pSttNd == &rIdxs[n]->GetStartNode()->GetNode())
                return n;
    }
    return rIdxs.size();
}

/// Whether the anchor walk in one direction, started where the caret is,
/// would reach a *different* note. This is the insert dialog's trial-cursor
/// guard (insfnote.cxx Init), tightened for the case the dialog's own
/// compare misses:
///
/// - the trial runs the same walk from the same position the real
///   `.uno:JumpToNext/PrevFootnote` will use - so a live button is a
///   promise the press actually lands on a different note, never a shot
///   in the dark;
/// - a landing on the caret's **own note** counts as no move. In a
///   single-note document both directions wrap onto the note itself
///   (`SearchLabel::EndWrapped`/`StartWrapped`), whose only visible effect
///   is the view scrolling to that note's anchor (found live 2026-10-25:
///   "the footnote went to the top of the page"). The dialog's
///   position-equality compare is kept as a second line of defence for a
///   caret sitting exactly on an anchor.
static bool lcl_canWalkToNote(const SwFootnoteIdxs& rIdxs,
                              const SwPosition& rPos, bool bNext)
{
    if (rIdxs.empty())
        return false;

    const size_t nCurrent = lcl_noteIndexAtPosition(rIdxs, rPos);

    SwCursor aTest(rPos, nullptr);
    const bool bMoved = bNext ? aTest.GotoNextFootnoteAnchor()
                              : aTest.GotoPrevFootnoteAnchor();
    if (!bMoved)
        return false;
    if (*aTest.GetPoint() == rPos)
        return false;   // the dialog's own compare, for a same-position landing

    const size_t nLanded = lcl_noteIndexAtPosition(rIdxs, *aTest.GetPoint());
    if (nLanded >= rIdxs.size())
        return false;   // a landing always sits on an anchor - refuse a miss
    return nLanded != nCurrent;
}

/// Implements getCommandValues(".inspire:GetFootnoteSettings?kind=footnote").
///
/// Reads the document's footnote (or endnote) block **straight off SwDoc** -
/// the same `SwFootnoteInfo` the "Footnotes and Endnotes" dialog edits.
///
/// No UNO in the path, and that is not a shortcut: the interface that would
/// carry this, `text.XFootnotesSettingsSupplier`, is declared in offapi and
/// implemented nowhere in sw (only the QA tests reference it), and
/// `SwXDocumentSettings` exposes one footnote property out of twelve. The C++
/// class is the only way in - and the fastest one.
///
/// The JSON is flat: these values come from C++ fields, not from `Any`s, so
/// there is no type tag to carry. `startAt` is the dialog's own 1-based view
/// of `m_nFootnoteOffset`.
void GetFootnoteSettings(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                         const std::map<OUString, OUString>& rArguments)
{
    SwDoc* pDoc = pDocShell->GetDoc();
    if (!pDoc)
        return;

    const bool bEndNote = lcl_isEndNote(rArguments);
    const SwEndNoteInfo& rInfo = bEndNote
        ? static_cast<const SwEndNoteInfo&>(pDoc->GetEndNoteInfo())
        : static_cast<const SwEndNoteInfo&>(pDoc->GetFootnoteInfo());

    rJsonWriter.put("kind", bEndNote ? "endnote" : "footnote");
    rJsonWriter.put("numberingType",
                    static_cast<sal_Int16>(rInfo.m_aFormat.GetNumberingType()));
    rJsonWriter.put("startAt", static_cast<sal_Int32>(rInfo.m_nFootnoteOffset) + 1);
    rJsonWriter.put("prefix", rInfo.GetPrefix());
    rJsonWriter.put("suffix", rInfo.GetSuffix());

    // How many marks the document actually carries - the card's "nothing
    // to act on yet" cue (the mockup's dim rule needs to know whether the
    // settings have any visible subject). Counting the footnote array is
    // the same enumerate the layout walks; endnotes are the marks flagged
    // IsEndNote.
    {
        const SwFootnoteIdxs& rIdxs = pDoc->GetFootnoteIdxs();
        sal_Int32 nCount = 0;
        for (size_t nPos = 0; nPos < rIdxs.size(); ++nPos)
            if (rIdxs[nPos]->GetFootnote().IsEndNote() == bEndNote)
                ++nCount;
        rJsonWriter.put("markCount", nCount);
    }

    // The card's Text row must always have a pickable name, exactly as the
    // dialog's listbox does (docfnote.cxx Reset: when the block never
    // carried an explicit coll it *shows the pool default* instead of
    // leaving the box empty). GetFootnoteTextColl() legitimately returns
    // null in that state; resolve the defaulted name through the pool id,
    // and the write side resolves it through GetParaStyle. Without this the
    // row read "None" (disabled) for the whole session even with a mark on
    // the page (found live 2026-10-24).
    UIName sStr;
    if (const SwTextFormatColl* pText = rInfo.GetFootnoteTextColl())
        rJsonWriter.put("textStyle", pText->GetName().toString());
    else
    {
        SwStyleNameMapper::FillUIName(
            bEndNote ? SwPoolFormatId::COLL_ENDNOTE : SwPoolFormatId::COLL_FOOTNOTE,
            sStr);
        rJsonWriter.put("textStyle", sStr.toString());
    }
    if (const SwCharFormat* pChar = rInfo.GetCharFormat(*pDoc))
        rJsonWriter.put("charStyle", pChar->GetName().toString());
    if (const SwCharFormat* pAnchor = rInfo.GetAnchorCharFormat(*pDoc))
        rJsonWriter.put("anchorStyle", pAnchor->GetName().toString());

    // The page style the note areas land on - the dialog's `pagestylelb`
    // (endnote page: always live; footnote page: live only while the marks
    // are collected at the end of the document, which is why the dialog
    // greys it at "End of page" - docfnote.cxx ToggleHdl). Both blocks carry
    // one, so both answer it: the card decides whether the row is live from
    // `position`, exactly as the dialog does. `GetPageDesc` resolves the
    // default when the block never carried an explicit desc, so the picker
    // always has a name.
    rJsonWriter.put("pageStyle", rInfo.GetPageDesc(*pDoc)->GetName().toString());

    // The note under the caret - the "This note" block of the card's More
    // options popover (custom mark, and the footnote ⇄ endnote conversion).
    // SwEditShell::GetCurFootnote is the shell's own test for "the cursor is
    // on a note anchor"; it fills the mark string and the kind, which is
    // everything the two rows need to seed. Absent when the caret is
    // elsewhere: the popover dims those rows rather than guessing.
    if (SwWrtShell* pWrtShell = pDocShell->GetWrtShell())
    {
        SwFormatFootnote aCur;
        const bool bOnNote = pWrtShell->GetCurFootnote(&aCur);
        rJsonWriter.put("cursorOnNote", bOnNote);
        if (bOnNote)
        {
            rJsonWriter.put("cursorMark", aCur.GetNumStr());
            rJsonWriter.put("cursorIsEndnote", aCur.IsEndNote());
        }

        // The More options popover's note-navigation pair. `.uno:
        // JumpToNext/PrevFootnote` walks the document's anchor index and
        // **wraps** at either end (SwCursor::Goto{Next,Prev}FootnoteAnchor,
        // SearchLabel::EndWrapped/StartWrapped) - in a single-note document
        // both directions land back on the note's own anchor, and the jump
        // is indistinguishable from "scroll the view to the footnote"
        // (reported live 2026-10-25). The engine's own insert dialog guards
        // exactly this case with a trial SwCursor (insfnote.cxx Init);
        // these two flags are that guard, computed here so the popover can
        // disable a button whose press would not actually move anywhere.
        const SwFootnoteIdxs& rIdxs = pDoc->GetFootnoteIdxs();
        const SwPosition& rCaret = *pWrtShell->GetCursor()->GetPoint();
        rJsonWriter.put("canGoPrev", lcl_canWalkToNote(rIdxs, rCaret, false));
        rJsonWriter.put("canGoNext", lcl_canWalkToNote(rIdxs, rCaret, true));
    }

    if (!bEndNote)
    {
        const SwFootnoteInfo& rFoot = pDoc->GetFootnoteInfo();
        rJsonWriter.put("position", static_cast<sal_Int16>(rFoot.m_ePos));
        rJsonWriter.put("counting", static_cast<sal_Int16>(rFoot.m_eNum));
        rJsonWriter.put("separatorText", rFoot.m_aQuoVadis);
        rJsonWriter.put("continuationNotice", rFoot.m_aErgoSum);
    }
}

/// Implements postInspireCommand(".inspire:SetFootnoteSettings?…").
///
/// Arguments as query parameters (`kind`, `property`, `value`), the shape
/// `KitHelper::parseCommandParameters` already parses for the read side: no
/// JSON body to build, no parser, no `Any` to box, no property name to look
/// up. One edit writes one field of a copy and then hands the whole block to
/// the **shell-level** `SwWrtShell::SetFootnoteInfo` / `SetEndNoteInfo` -
/// the dialog's OK handler does the same (docfnote.cxx FillItemSet ->
/// SwEditShell::Set…), and it means a rejected value cannot leave the block
/// half-written.
///
/// The shell level is not a nicety: `SwEditShell::SetFootnoteInfo` brackets
/// the doc write with `StartAllAction` … `CallChgLnk` … `EndAllAction`
/// (editsh.cxx) - the EndAllAction is what flushes the layout invalidations
/// to the tiled canvas. Calling the doc-level `SwDoc::SetFootnoteInfo`
/// directly mutates the model but never repaints, and the document keeps
/// showing the old settings until something else invalidates (found live
/// 2026-10-24: the card's read-back showed new values over an old canvas).
bool SetFootnoteSettings(SwDocShell* pDocShell,
                         const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwDoc* pDoc = pDocShell->GetDoc();
    if (!pDoc || !pWrtShell)
        return false;

    auto itProperty = rArguments.find(u"property"_ustr);
    auto itValue = rArguments.find(u"value"_ustr);
    if (itProperty == rArguments.end() || itValue == rArguments.end())
        return false;

    const OUString& rProperty = itProperty->second;
    const OUString& rValue = itValue->second;
    const bool bEndNote = lcl_isEndNote(rArguments);

    SwFootnoteInfo aFoot = pDoc->GetFootnoteInfo();
    SwEndNoteInfo aEnd = pDoc->GetEndNoteInfo();
    SwEndNoteInfo& rInfo = bEndNote ? static_cast<SwEndNoteInfo&>(aEnd)
                                    : static_cast<SwEndNoteInfo&>(aFoot);

    if (rProperty == u"NumberingType")
        rInfo.m_aFormat.SetNumberingType(static_cast<SvxNumType>(o3tl::toInt32(rValue)));
    else if (rProperty == u"StartAt")
        rInfo.m_nFootnoteOffset
            = static_cast<sal_uInt16>(std::max<sal_Int32>(1, o3tl::toInt32(rValue)) - 1);
    else if (rProperty == u"Prefix")
        rInfo.SetPrefix(rValue);
    else if (rProperty == u"Suffix")
        rInfo.SetSuffix(rValue);
    else if (rProperty == u"Counting" && !bEndNote)
    {
        aFoot.m_eNum = static_cast<SwFootnoteNum>(
            std::clamp<sal_Int32>(o3tl::toInt32(rValue), FTNNUM_PAGE, FTNNUM_DOC));
        // The dialog's NumCountHdl (docfnote.cxx): a pagewise or chapterwise
        // counter restarts constantly, so "Start at" is meaningless - the
        // combo handler pins the spinner back to 1 and OK writes it. Same
        // net model state in one write.
        if (aFoot.m_eNum != FTNNUM_DOC)
            aFoot.m_nFootnoteOffset = 0;
    }
    else if (rProperty == u"Position" && !bEndNote)
    {
        aFoot.m_ePos = o3tl::toInt32(rValue) == FTNPOS_PAGE ? FTNPOS_PAGE : FTNPOS_CHAPTER;
        // The dialog's ToggleHdl (docfnote.cxx): with marks collected at the
        // chapter, pagewise/chapterwise numbering cannot be used - the combo
        // is reduced to "Per document" (SelectNumbering(FTNNUM_DOC)). Same
        // net model state in one write.
        if (aFoot.m_ePos == FTNPOS_CHAPTER)
            aFoot.m_eNum = FTNNUM_DOC;
    }
    else if (rProperty == u"SeparatorText" && !bEndNote)
        aFoot.m_aQuoVadis = rValue;
    else if (rProperty == u"ContinuationNotice" && !bEndNote)
        aFoot.m_aErgoSum = rValue;
    else if (rProperty == u"TextStyle")
    {
        // The dialog's FillItemSet resolves the para template with
        // GETSTYLE_CREATEANY (docfnote.cxx:357): a pool style the document
        // has not instantiated yet is materialized on demand. A bare
        // FindTextFormatCollByName only searches the document's own
        // collections, so every pool-only pick refused, the write reported
        // false, and the card's authoritative re-read put the old pick back
        // (found live 2026-10-24: every Text pick "reverted").
        SwTextFormatColl* pColl = pWrtShell->GetParaStyle(UIName(rValue),
                                                          SwWrtShell::GETSTYLE_CREATEANY);
        if (!pColl)
            return false;
        rInfo.SetFootnoteTextColl(*pColl);
    }
    else if (rProperty == u"CharStyle" || rProperty == u"AnchorStyle")
    {
        // The dialog's lcl_GetCharFormat (docfnote.cxx:313) falls back to
        // the style-sheet pool, so the picker's every entry resolves.
        // GETSTYLE_CREATESOME is the shell's same contract: find in the
        // document, else materialize the pooled format for a pool name.
        // Bare FindCharFormatByName refused "Bullets", "Line Numbering",
        // "Placeholder"… (pool-only names) and the pick visibly reverted.
        SwCharFormat* pFormat = pWrtShell->GetCharStyle(UIName(rValue),
                                                        SwWrtShell::GETSTYLE_CREATESOME);
        if (!pFormat)
            return false;
        if (rProperty == u"CharStyle")
            rInfo.SetCharFormat(pFormat);
        else
            rInfo.SetAnchorCharFormat(pFormat);
    }
    else if (rProperty == u"PageStyle")
    {
        // The dialog's `pagestylelb` (docfnote.cxx FillItemSet:
        // `pInf->ChgPageDesc(m_pSh->FindPageDescByName(UIName(...), true))`).
        // The `true` creates the desc on demand, same contract here - a
        // rejected name is a refused write, never a silent default.
        //
        // Both blocks: an endnote area always lands on a page style, and a
        // footnote area does too once the marks are collected at the end of
        // the document (Position = End of document). The dialog only greys
        // the combo in the per-page case - it still writes the value, so the
        // card's dimmed-at-Bottom-of-page row stays a live write target the
        // moment Position moves.
        SwPageDesc* pDesc = pWrtShell->FindPageDescByName(
            UIName(rValue), true);
        if (!pDesc)
            return false;
        rInfo.ChgPageDesc(pDesc);
    }
    else
        return false;

    if (bEndNote)
        pWrtShell->SetEndNoteInfo(aEnd);
    else
        pWrtShell->SetFootnoteInfo(aFoot);
    return true;
}

/// Delete the document-last note mark of one kind through the model.
///
/// The anchor is the first character of the SwTextFootnote text attribute,
/// at GetStart() in its body-text node. We pin a SwPaM over exactly that
/// character and delete through the document rather than driving the shell
/// cursor - so the route never depends on where the caret currently sits
/// (the card may be used while the caret is in a footnote, a table, or a
/// live selection). Deleting the anchor character is what removes the mark.
///
/// The caller owns the undo step and the action brackets: one mark is one
/// undo, and "delete all" is one undo for the whole sweep.
static bool lcl_deleteLastNoteMark(SwDoc& rDoc, bool bEndNote)
{
    const SwFootnoteIdxs& rIdxs = rDoc.GetFootnoteIdxs();
    SwTextFootnote* pFound = nullptr;
    for (size_t nPos = 0; nPos < rIdxs.size(); ++nPos)
        if (rIdxs[nPos]->GetFootnote().IsEndNote() == bEndNote)
            pFound = rIdxs[nPos];   // sorted_vector: last match = document-last
    if (!pFound)
        return false;

    SwTextNode& rNode = const_cast<SwTextNode&>(pFound->GetTextNode());
    const sal_Int32 nAnchor = pFound->GetStart();
    SwPaM aPam(rNode, nAnchor);
    aPam.SetMark();
    aPam.GetPoint()->Assign(rNode, nAnchor + 1);
    return rDoc.getIDocumentContentOperations().DeleteAndJoin(aPam);
}

/// Implements postInspireCommand(".inspire:DeleteFootnoteMark?kind=…").
///
/// Writer has no footnote delete command because deletion is not a settings
/// write - a mark disappears when its anchor character is deleted, exactly
/// as if the user selected the anchor glyph and pressed Delete. The sidebar
/// card's Delete action lands here: find the document-last mark of the
/// requested kind (the one the card's own Insert most likely just made),
/// build a one-character range around its anchor, and delete it through the
/// document. The model detaches the footnote frame and renumbers the rest,
/// and the undo step and the canvas invalidation are the stock ones.
bool DeleteFootnoteMark(SwDocShell* pDocShell,
                        const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwDoc* pDoc = pDocShell->GetDoc();
    if (!pDoc || !pWrtShell)
        return false;

    const bool bEndNote = lcl_isEndNote(rArguments);

    pWrtShell->StartUndo(SwUndoId::DELETE);
    pWrtShell->StartAllAction();
    bool bRet = lcl_deleteLastNoteMark(*pDoc, bEndNote);
    // InvalidateWindows (not AddPaintRect) is what repaints under LOK: it
    // routes the full layout area to AddPendingKitInvalidation, which emits
    // the invalidatetiles callback the tiled canvas needs after the mark
    // and its frame are removed and the rest re-number.
    if (bRet && pWrtShell->GetLayout())
        pWrtShell->InvalidateWindows(pWrtShell->GetLayout()->getFrameArea());
    pWrtShell->CallChgLnk();
    pWrtShell->EndAllAction();
    pWrtShell->EndUndo(SwUndoId::DELETE);
    return bRet;
}

/// Implements postInspireCommand(".inspire:DeleteAllFootnoteMarks?kind=…").
///
/// The card's "Delete all footnotes…" - the cleanup a manuscript needs
/// before it becomes an endnote document (or the other way round). The
/// engine has no bulk delete either: the navigator's "make all footnotes
/// endnotes" works by *selecting every anchor* and calling SetCurFootnote
/// (content.cxx), which is a conversion, not a delete. So this sweeps the
/// same single-mark delete the card's own Delete uses, from the document's
/// last mark backwards, under **one** undo step: the user asked for one
/// action and one ⌘Z must put it all back.
bool DeleteAllFootnoteMarks(SwDocShell* pDocShell,
                            const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    SwDoc* pDoc = pDocShell->GetDoc();
    if (!pDoc || !pWrtShell)
        return false;

    const bool bEndNote = lcl_isEndNote(rArguments);

    // Count first: the loop's own guard, so a mark that refuses to delete
    // cannot spin forever.
    sal_Int32 nRemaining = 0;
    for (const auto& pIdx : pDoc->GetFootnoteIdxs())
        if (pIdx->GetFootnote().IsEndNote() == bEndNote)
            ++nRemaining;
    if (!nRemaining)
        return false;

    pWrtShell->StartUndo(SwUndoId::DELETE);
    pWrtShell->StartAllAction();
    sal_Int32 nDeleted = 0;
    while (nRemaining-- > 0 && lcl_deleteLastNoteMark(*pDoc, bEndNote))
        ++nDeleted;
    if (nDeleted && pWrtShell->GetLayout())
        pWrtShell->InvalidateWindows(pWrtShell->GetLayout()->getFrameArea());
    pWrtShell->CallChgLnk();
    pWrtShell->EndAllAction();
    pWrtShell->EndUndo(SwUndoId::DELETE);
    return nDeleted > 0;
}

/// Implements postInspireCommand(".inspire:SetFootnoteMark?mark=…").
///
/// The custom mark Writer lets a note carry instead of a number - `*`, `†`,
/// `‡`, or any string. The engine's insert dialog owns this today
/// (insfnote.cxx Apply: `SwFormatFootnote aNote; aNote.SetNumStr(...);
/// SetCurFootnote(aNote)`), and it is only reachable while inserting; the
/// card's More options popover edits the note under the caret instead.
///
/// `SetCurFootnote` is the shell's own write: it keeps the note's kind and
/// re-attaches the attribute, so the layout renumbers and the canvas
/// repaints through the stock path. An empty `mark` means automatic - the
/// dialog's own "automatic" radio.
bool SetFootnoteMark(SwDocShell* pDocShell,
                     const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;

    auto itMark = rArguments.find(u"mark"_ustr);
    if (itMark == rArguments.end())
        return false;

    SwFormatFootnote aCur;
    if (!pWrtShell->GetCurFootnote(&aCur))
        return false;   // the caret is not on a note anchor - nothing to edit

    SwFormatFootnote aNote(aCur.IsEndNote());
    aNote.SetNumStr(itMark->second);
    return pWrtShell->SetCurFootnote(aNote);
}

/// Implements postInspireCommand(".inspire:SetFootnoteType?kind=…").
///
/// Convert the note under the caret in place: a footnote becomes an endnote
/// and back. Same `SetCurFootnote` call as the mark route, with the kind
/// flipped and the current mark carried over, so a `*`-marked note stays
/// `*`-marked after the move. The navigator's "make all footnotes endnotes"
/// is this same call over a multi-anchor selection (content.cxx); one note
/// at a time is what the card offers, because a bulk conversion rewrites the
/// document and belongs behind its own confirmation.
bool SetFootnoteType(SwDocShell* pDocShell,
                     const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;

    const bool bEndNote = lcl_isEndNote(rArguments);

    SwFormatFootnote aCur;
    if (!pWrtShell->GetCurFootnote(&aCur))
        return false;
    if (aCur.IsEndNote() == bEndNote)
        return true;    // already the requested kind - idempotent, not a failure

    SwFormatFootnote aNote(bEndNote);
    aNote.SetNumStr(aCur.GetNumStr());
    return pWrtShell->SetCurFootnote(aNote);
}

/// srtdlg.cxx's lcl_GetSelTable, verbatim: the shape of the current table
/// selection as the Sort dialog bounds its column/row spinners - selected
/// lines, and boxes in the first selected line.
static bool lcl_GetSortSelTable(SwWrtShell const& rSh, sal_uInt16& rX, sal_uInt16& rY)
{
    const SwTableNode* pTableNd = rSh.IsCursorInTable();
    if (!pTableNd)
        return false;

    FndBox_ aFndBox(nullptr, nullptr);

    // look for all boxes / lines
    {
        SwSelBoxes aSelBoxes;
        ::GetTableSel(rSh, aSelBoxes);
        FndPara aPara(aSelBoxes, &aFndBox);
        const SwTable& rTable = pTableNd->GetTable();
        ForEach_FndLineCopyCol(const_cast<SwTableLines&>(rTable.GetTabLines()), &aPara);
    }
    rX = aFndBox.GetLines().size();
    if (!rX)
        return false;

    rY = aFndBox.GetLines().front()->GetBoxes().size();
    return true;
}

/// Implements getCommandValues(".inspire:GetSortContext").
///
/// One read that orients the Sort card - nothing to preview, the card's
/// controls are user-chosen. `rows`/`cols` use the dialog's own arithmetic
/// (lcl_GetSelTable moved above); `lang` is the app language, the dialog's
/// own default for its language picker (srtdlg.cxx:171).
void GetSortContext(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return;

    const bool bInTable = pWrtShell->IsCursorInTable() != nullptr;
    rJsonWriter.put("inTable", bInTable);
    rJsonWriter.put("tableMode", pWrtShell->IsTableMode());

    const LanguageType nLang = GetAppLanguage();
    rJsonWriter.put("lang", static_cast<sal_Int32>(static_cast<sal_uInt16>(nLang)));

    if (!bInTable)
        return;

    sal_uInt16 nX = 0, nY = 0;
    if (lcl_GetSortSelTable(*pWrtShell, nX, nY))
    {
        // The dialog's semantics: sorting rows, the column spinner maxes at
        // the boxes of the first line (nY); sorting columns, at the lines
        // (nX). The card labels these cols/rows.
        rJsonWriter.put("rows", static_cast<sal_Int32>(nX));
        rJsonWriter.put("cols", static_cast<sal_Int32>(nY));
    }
}

/// Implements postInspireCommand(".inspire:Sort?...").
///
/// The write half of the Sort dialog (srtdlg.cxx's Apply()): builds
/// `SwSortOptions` from the query parameters and hands them to
/// `SwWrtShell::Sort` under StartAllAction, exactly the dialog's call shape.
/// Parameters (percent-decoded by `KitHelper::parseCommandParameters`):
///
/// - dir: "cols" | "rows" - the dialog's Columns/Rows direction ["rows"]
/// - deli: "tab", or the separator character itself ["tab"]
/// - lang: LanguageType id, 0 keeps the app language
/// - matchCase: "1" case-sensitive, "0" ignore-case ["0"]
/// - key[n]=col:type:asc for n=1..3; `type` is "numeric" or a collator
///   algorithm id. The dialog's "Numeric" entry clears the type, and
///   `SwSortKey` derives bIsNumeric from the empty sSortType - the wire
///   mirrors that rule ("numeric" -> empty sSortType).
///
/// A malformed key parameter rejects the whole request: a partially built
/// option set would sort with defaults the user never asked for.
bool ApplySort(SwDocShell* pDocShell, const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;

    // Keys first: reject before touching any option state.
    SwSortOptions aOptions;
    for (int n = 1; n <= 3; ++n)
    {
        const OUString sKeyName = "key" + OUString::number(n);
        auto itKey = rArguments.find(sKeyName);
        if (itKey == rArguments.end())
            continue;

        sal_Int32 nIdx = 0;
        const OUString& rSpec = itKey->second;
        const OUString sCol = rSpec.getToken(0, ':', nIdx);
        const OUString sType = rSpec.getToken(0, ':', nIdx);
        const OUString sAsc = rSpec.getToken(0, ':', nIdx);
        if (nIdx <= 0 || sAsc.isEmpty())
            return false;

        const sal_Int32 nCol = std::max<sal_Int32>(1, o3tl::toInt32(sCol));
        // The dialog clears the type for its "Numeric" entry; SwSortKey's
        // ctor sets bIsNumeric from the empty sSortType. Algorithm ids are
        // plain ASCII tokens, no escaping concerns.
        const OUString sSortType = sType == u"numeric" ? OUString() : sType;
        aOptions.aKeys.push_back(SwSortKey(static_cast<sal_uInt16>(nCol), sSortType,
                                           sAsc == u"desc" ? SwSortOrder::Descending
                                                           : SwSortOrder::Ascending));
    }
    if (aOptions.aKeys.empty())
        return false;

    OUString sDir;
    if (auto it = rArguments.find(u"dir"_ustr); it != rArguments.end())
        sDir = it->second;
    aOptions.eDirection = sDir == u"cols" ? SwSortDirection::Columns : SwSortDirection::Rows;

    // The dialog's GetDelimChar: tab by default, else the entry's first
    // character (a table sort ignores it - the dialog disables those
    // radios in-table at srtdlg.cxx:131).
    sal_Unicode cDeli = '\t';
    if (auto it = rArguments.find(u"deli"_ustr); it != rArguments.end())
    {
        if (it->second != u"tab" && !it->second.isEmpty())
            cDeli = it->second[0];
    }
    aOptions.cDeli = cDeli;

    LanguageType nLang = GetAppLanguage();
    if (auto it = rArguments.find(u"lang"_ustr); it != rArguments.end())
    {
        const sal_Int32 nWire = o3tl::toInt32(it->second);
        if (nWire > 0)
            nLang = static_cast<LanguageType>(nWire);
    }
    aOptions.nLanguage = nLang;

    bool bCaseSensitive = false;
    if (auto it = rArguments.find(u"matchCase"_ustr); it != rArguments.end())
        bCaseSensitive = it->second == u"1";
    aOptions.bIgnoreCase = !bCaseSensitive;

    aOptions.bTable = pWrtShell->IsTableMode();

    bool bRet;
    {
        SwWait aWait(*pDocShell, true);
        pWrtShell->StartAllAction();
        bRet = pWrtShell->Sort(aOptions);
        if (bRet)
            pWrtShell->SetModified();
        pWrtShell->EndAllAction();
    }
    return bRet;
}

/// Implements getCommandValues(".inspire:GetNumberFormat").
///
/// Reads the current box selection's number format exactly the way the
/// table's "Number Format" dialog State() does (tabsh.cxx:773): the shell
/// call rides the selected cell range and falls back to the cursor's own
/// cell when no range is selected. A mixed selection has no FORMAT entry
/// (tdf#132111), and a box without an explicit format answers none - the
/// card treats both as nil, the engine's honest answer.
///
/// `sample` is the formatter's own rendering of the box value, the same
/// preview value the dialog feeds on.
void GetNumberFormat(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return;

    rJsonWriter.put("inTable", pWrtShell->IsCursorInTable() != nullptr);

    SfxItemSetFixed<RES_BOXATR_FORMAT, RES_BOXATR_FORMAT, RES_BOXATR_VALUE, RES_BOXATR_VALUE>
        aBoxSet(pWrtShell->GetAttrPool());
    if (!pWrtShell->GetTableBoxFormulaAttrs(aBoxSet))
        return;

    SvNumberFormatter* pFormatter = pWrtShell->GetNumberFormatter();

    sal_uInt32 nKey = NUMBERFORMAT_ENTRY_NOT_FOUND;
    if (const SwTableBoxNumFormat* pFormat = aBoxSet.GetItemIfSet(RES_BOXATR_FORMAT))
    {
        nKey = pFormat->GetValue();
        rJsonWriter.put("formatKey", static_cast<sal_Int64>(nKey));
        if (pFormatter)
            if (const SvNumberformat* pEntry = pFormatter->GetEntry(nKey))
                rJsonWriter.put("code", pEntry->GetFormatstring());
    }

    if (nKey != NUMBERFORMAT_ENTRY_NOT_FOUND)
    {
        if (const SwTableBoxValue* pValue = aBoxSet.GetItemIfSet(RES_BOXATR_VALUE))
        {
            if (pFormatter)
            {
                OUString sOut;
                const Color* pColor = nullptr;
                pFormatter->GetOutputString(pValue->GetValue(), nKey, sOut, &pColor);
                rJsonWriter.put("sample", sOut);
            }
        }
    }
}

/// Implements postInspireCommand(".inspire:SetNumberFormat").
///
/// The write half of the "Number Format" dialog, through the same code path
/// as `.uno:NumberFormat` (tabsh.cxx:1932): resolve a formatter key from
/// either `standard=NAME` (one of the shell's FN_NUMBER_* shortcuts, TEXT
/// mapping to the box-attribute's default text format) or `code=...`
/// (GetEntryKey, then PutEntry on miss - a bad code is rejected by the
/// formatter itself), then write the one RES_BOXATR_FORMAT attribute via
/// SetTableBoxFormulaAttrs. The language follows the cursor, exactly as
/// ExecNumberFormat takes it.
///
/// Ack contract: `true` means the attribute was written; the card's
/// mandatory re-read shows the resolved key (an unchanged read-back is the
/// dialog's silent rejection).
bool SetNumberFormat(SwDocShell* pDocShell, const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;

    SvNumberFormatter* pFormatter = pWrtShell->GetNumberFormatter();
    if (!pFormatter)
        return false;

    const LanguageType eLang = pWrtShell->GetCurLang();
    sal_uInt32 nNumberFormat = NUMBERFORMAT_ENTRY_NOT_FOUND;

    if (auto it = rArguments.find(u"code"_ustr); it != rArguments.end() && !it->second.isEmpty())
    {
        OUString aCode(it->second);
        nNumberFormat = pFormatter->GetEntryKey(aCode, eLang);
        if (NUMBERFORMAT_ENTRY_NOT_FOUND == nNumberFormat)
        {
            // Re-enter
            sal_Int32 nErrPos;
            SvNumFormatType nType;
            if (!pFormatter->PutEntry(aCode, nErrPos, nType, nNumberFormat, eLang))
                nNumberFormat = NUMBERFORMAT_ENTRY_NOT_FOUND;
        }
    }
    else if (auto itStandard = rArguments.find(u"standard"_ustr); itStandard != rArguments.end())
    {
        SvNumFormatType nFormatType = SvNumFormatType::ALL;
        sal_uInt16 nOffset = 0;
        const OUString& rStandard = itStandard->second;
        if (rStandard == u"NUMBER")
            nFormatType = SvNumFormatType::NUMBER;
        else if (rStandard == u"TWODEC")
        {
            nFormatType = SvNumFormatType::NUMBER;
            nOffset = NF_NUMBER_1000DEC2;
        }
        else if (rStandard == u"SCIENTIFIC")
            nFormatType = SvNumFormatType::SCIENTIFIC;
        else if (rStandard == u"DATE")
            nFormatType = SvNumFormatType::DATE;
        else if (rStandard == u"TIME")
            nFormatType = SvNumFormatType::TIME;
        else if (rStandard == u"CURRENCY")
            nFormatType = SvNumFormatType::CURRENCY;
        else if (rStandard == u"PERCENT")
            nFormatType = SvNumFormatType::PERCENT;
        else if (rStandard == u"TEXT")
        {
            // The box-attribute's own default: "the number formatter's
            // default locale's @ Text format" (cellatr.hxx).
            nNumberFormat = getSwDefaultTextFormat();
        }
        else
            return false;

        if (nFormatType != SvNumFormatType::ALL)
            nNumberFormat = pFormatter->GetStandardFormat(nFormatType, eLang) + nOffset;
    }
    else
        return false;

    if (NUMBERFORMAT_ENTRY_NOT_FOUND == nNumberFormat)
        return false;

    SfxItemSetFixed<RES_BOXATR_FORMAT, RES_BOXATR_FORMAT> aBoxSet(pWrtShell->GetAttrPool());
    aBoxSet.Put(SwTableBoxNumFormat(nNumberFormat));
    pWrtShell->SetTableBoxFormulaAttrs(aBoxSet);
    return true;
}

/// Implements getCommandValues(".inspire:GetWatermark").
///
/// The native Watermark popover's seed. `SwEditShell::GetWatermark` is the
/// same read the engine's own dialog performs: `watermarkdialog.cxx`
/// InitFields asks the SID_WATERMARK dispatcher for its state, and
/// `docst.cxx` fills that state from this call - so the popover and the
/// dialog cannot disagree about what is on the page.
///
/// An absent watermark answers as an **empty text**, not as a sentinel and
/// not as an error: the popover's "insert" state is `text.isEmpty()`, the
/// same test `SwEditShell::SetWatermark` uses for its remove case
/// (`bNoWatermark`, edfcol.cxx), so one flag cannot disagree with the other.
void GetWatermark(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return;

    const SfxWatermarkItem aItem = pWrtShell->GetWatermark();
    rJsonWriter.put("text", aItem.GetText());
    rJsonWriter.put("font", aItem.GetFont());
    rJsonWriter.put("angle", static_cast<sal_Int32>(aItem.GetAngle()));
    rJsonWriter.put("transparency", static_cast<sal_Int32>(aItem.GetTransparency()));
    // 0xRRGGBB, the same packing the dialog hands to `.uno:Watermark`'s
    // Color item (watermarkdialog.cxx OKButtonHdl: GetRGBColor()).
    rJsonWriter.put("color", static_cast<sal_Int32>(aItem.GetColor().GetRGBColor()));

    // The popover's Pages row. `pageStyle` is the style the caret is on (the
    // one "Only this page style" would write to); the two counts say whether
    // a scope choice is meaningful at all (a document that uses one page
    // style has no second answer) and which scope is currently in force
    // (nWith == nUsed is "all pages", 0 < nWith < nUsed is "some").
    {
        const SwPageDesc& rDesc = pWrtShell->GetPageDesc(pWrtShell->GetCurPageDesc());
        ProgName aProg;
        SwStyleNameMapper::FillProgName(rDesc.GetName(), aProg,
                                        SwGetPoolIdFromName::PageDesc);
        UIName aUi;
        SwStyleNameMapper::FillUIName(aProg, aUi, SwGetPoolIdFromName::PageDesc);
        rJsonWriter.put("pageStyle", aUi.toString());
    }
    sal_Int32 nUsed = 0;
    sal_Int32 nWithWatermark = 0;
    pWrtShell->GetWatermarkPageStyles(nUsed, nWithWatermark);
    rJsonWriter.put("pageStyleCount", nUsed);
    rJsonWriter.put("watermarkedPageStyleCount", nWithWatermark);
}

/// Implements postInspireCommand(".inspire:SetWatermark?text=…&font=…&angle=…&transparency=…&color=…").
///
/// One call to `SwEditShell::SetWatermark` - exactly what the dialog reaches
/// through `.uno:Watermark`'s item arguments (docsh2.cxx, SID_WATERMARK), so
/// this route adds a seam, not a second model path.
///
/// **The empty text is not an error.** It is the dialog's own remove case
/// (`bNoWatermark` in edfcol.cxx): every page style that carries a header
/// loses its watermark shape and styles without one are left alone. That is
/// what makes the popover's Remove button possible without a second route.
///
/// No argument is mandatory: a missing angle keeps the dialog's 45° default
/// and a missing transparency its 50%, because a partial write should mean
/// "leave that alone", not "reset to zero" (the sal_Int32 → sal_Int16
/// narrowing trap this file's footnote route already documents).
bool SetWatermark(SwDocShell* pDocShell, const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;

    auto lcl_arg = [&rArguments](std::u16string_view rName) -> OUString {
        if (auto it = rArguments.find(OUString(rName)); it != rArguments.end())
            return it->second;
        return OUString();
    };

    SfxWatermarkItem aItem;
    aItem.SetText(lcl_arg(u"text"));

    const OUString sFont = lcl_arg(u"font");
    if (!sFont.isEmpty())
        aItem.SetFont(sFont);

    const OUString sAngle = lcl_arg(u"angle");
    aItem.SetAngle(static_cast<sal_Int16>(std::clamp<sal_Int32>(
        sAngle.isEmpty() ? 45 : o3tl::toInt32(sAngle), 0, 359)));

    const OUString sTransparency = lcl_arg(u"transparency");
    aItem.SetTransparency(static_cast<sal_Int16>(std::clamp<sal_Int32>(
        sTransparency.isEmpty() ? 50 : o3tl::toInt32(sTransparency), 0, 100)));

    const OUString sColor = lcl_arg(u"color");
    if (!sColor.isEmpty())
        // Color(sal_uInt32) is consteval in this tree (a compile-time-only
        // ctor); the tagged one takes a runtime value.
        aItem.SetColor(Color(ColorTransparency,
                             static_cast<sal_uInt32>(o3tl::toInt32(sColor))));

    // Scope: "page" limits the write to the page style the caret is on -
    // the popover's "Only this page style". Anything else is the dialog's
    // own behaviour (every page style).
    //
    // The style is resolved **here**, not passed in: the client would have
    // to name it in the form `XNameAccess::getElementNames` returns, and a
    // mismatch between that and `SwPageDesc::GetName` is silent (the loop
    // skips every style and the write reports success). Resolving through
    // the same `FillProgName` the read uses keeps the two sides in one form.
    if (lcl_arg(u"scope") == u"page")
    {
        const SwPageDesc& rDesc
            = pWrtShell->GetPageDesc(pWrtShell->GetCurPageDesc());
        ProgName aProg;
        SwStyleNameMapper::FillProgName(rDesc.GetName(), aProg,
                                        SwGetPoolIdFromName::PageDesc);
        pWrtShell->SetWatermark(aItem, aProg.toString());
    }
    else
    {
        pWrtShell->SetWatermark(aItem);
    }
    pWrtShell->SetModified();
    return true;
}

/// Implements getCommandValues(".inspire:GetParagraphText?paragraph=N").
/// Forward-declared here; defined beside the span write it answers for.
void GetParagraphText(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                      const std::map<OUString, OUString>& rArguments);

void SwXTextDocument::getCommandValues(tools::JsonWriter& rJsonWriter, std::string_view rCommand)
{
    using namespace std::string_view_literals;
    std::map<OUString, OUString> aMap
        = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));

    if (o3tl::starts_with(rCommand, ".uno:TextFormFields"sv))
    {
        GetTextFormFields(rJsonWriter, m_pDocShell, aMap);
    }
    if (o3tl::starts_with(rCommand, ".uno:TextFormField"sv))
    {
        GetTextFormField(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".inspire:GetSortContext"sv))
    {
        GetSortContext(rJsonWriter, m_pDocShell);
    }
    else if (o3tl::starts_with(rCommand, ".inspire:GetNumberFormat"sv))
    {
        GetNumberFormat(rJsonWriter, m_pDocShell);
    }
    else if (o3tl::starts_with(rCommand, ".inspire:GetFootnoteSettings"sv))
    {
        GetFootnoteSettings(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".inspire:GetWatermark"sv))
    {
        GetWatermark(rJsonWriter, m_pDocShell);
    }
    else if (o3tl::starts_with(rCommand, ".uno:SetDocumentProperties"sv))
    {
        GetDocumentProperties(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:Bookmarks"sv))
    {
        GetBookmarks(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:Fields"sv))
    {
        GetFields(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:Sections"sv))
    {
        GetSections(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:Bookmark"sv))
    {
        GetBookmark(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:Field"sv))
    {
        GetField(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:ExtractDocumentStructure"sv))
    {
        GetDocStructure(rJsonWriter, m_pDocShell, aMap);
    }
    else if (o3tl::starts_with(rCommand, ".uno:ExtractLinkTargets"sv))
    {
        GetExtractLinkTargets(rJsonWriter, m_pDocShell);
    }
    else if (o3tl::starts_with(rCommand, ".uno:Layout"sv))
    {
        GetLayout(rJsonWriter, m_pDocShell);
    }
    else if (o3tl::starts_with(rCommand, ".inspire:GetParagraphText"sv))
    {
        GetParagraphText(rJsonWriter, m_pDocShell, aMap);
    }
}

/// Selects the whole paragraph the cursor sits in, minus its paragraph
/// return, so a write can replace it.
///
/// Why this exists: `.inspire:InsertText` replaces a live selection, and a
/// paragraph-scoped ask - "rewrite this sentence" typed with the cursor in the
/// sentence - has no selection to replace. Without it the answer concatenated
/// onto its own source. The caller selects first and the ordinary replace path
/// below then stomps the selection, so the whole thing stays one REPLACE undo
/// step: a selection is not an undo entry, so nothing extra lands on the stack.
bool SelectCaretParagraph(SwWrtShell* pWrtShell)
{
    SwTextNode* pTextNode = pWrtShell->GetCursor()->GetPoint()->GetNode().GetTextNode();
    if (!pTextNode)
        return false;
    // The node's text IS the paragraph: Writer stores the paragraph break
    // as the node boundary, not as a trailing character (the .txt export
    // writes this string verbatim followed by one line end, which proves
    // it). Select the whole of it; a selection cannot swallow a break
    // that is not in the string.
    const sal_Int32 nLen = pTextNode->GetText().getLength();
    if (nLen <= 0)
        return false;   // an empty paragraph has nothing to replace
    SwPaM aPam(*pTextNode, 0);
    aPam.SetMark();
    aPam.GetPoint()->Assign(*pTextNode, nLen);
    pWrtShell->SetSelection(aPam);
    return true;
}

/// Replaces one UTF-16 span inside the caret's paragraph, leaving every
/// other run of that paragraph - and therefore its formatting - untouched.
///
/// Why this exists: whole-paragraph replacement (`scope=paragraph` +
/// `SelectCaretParagraph`) is one REPLACE step but it discards the
/// paragraph's mixed runs, hyperlinks, fields and anchors. A proofreader's
/// correction touches a few characters and must not cost the rest.
///
/// `start` and `len` name the span in the paragraph's own UTF-16 units -
/// the same units `.inspire:GetText` reports through `caretOffset`, and
/// the units a `SwPaM` offsets a text node by. The caller has mapped them
/// from the scan-time anchor through the corrections it already applied;
/// the engine's only duty is to refuse a span that cannot be expressed
/// exactly: out of bounds, or cutting a UTF-16 surrogate pair.
///
/// The replace goes through `SwWrtShell::Insert` on the fresh selection,
/// so it lands as the same one-REPLACE undo step the paragraph write
/// makes - the ownership walk sees nothing new.
bool InsertSpanInCaretParagraph(SwWrtShell* pWrtShell,
                                sal_Int32 nStart, sal_Int32 nLen)
{
    SwTextNode* pTextNode = pWrtShell->GetCursor()->GetPoint()->GetNode().GetTextNode();
    if (!pTextNode)
        return false;
    // The node's text is the whole paragraph (see SelectCaretParagraph):
    // every offset in it is replaceable, including the last character.
    const OUString aNodeText = pTextNode->GetText();
    const sal_Int32 nTextLen = aNodeText.getLength();
    if (nStart < 0 || nLen <= 0 || nStart > nTextLen || nLen > nTextLen - nStart)
        return false;
    // A span whose edge cuts a surrogate pair cannot be expressed in
    // whole characters; writing half of an emoji is not a correction.
    const auto bHighSurrogate = [](sal_Unicode c) {
        return c >= 0xD800 && c <= 0xDBFF;
    };
    if ((nStart > 0 && bHighSurrogate(aNodeText[nStart - 1]))
        || bHighSurrogate(aNodeText[nStart + nLen - 1]))
        return false;
    SwPaM aPam(*pTextNode, nStart);
    aPam.SetMark();
    aPam.GetPoint()->Assign(*pTextNode, nStart + nLen);
    pWrtShell->SetSelection(aPam);
    return true;
}

/// The Nth body paragraph as a text node, counted in node order.
///
/// Why address by count rather than by the view caret: the caret walk this
/// replaces (a `GoToNextPara` hop per correction, in the client) moved what
/// the user was reading on every write. The body text nodes in array order
/// are the same paragraphs the `.txt` export reports lines for (plain body
/// prose - the scan's target), so an index names one paragraph to both the
/// read (`GetParagraphText`) and the write (`InsertSpanInParagraph`) here,
/// and the caller proves identity by text before writing: a document whose
/// node walk disagrees with its export (tables, frames) reads back a
/// different paragraph text than the caller approved, and the write is
/// refused - never mis-aimed.
///
/// Returns nullptr when `nIndex` is past the body. Content nodes that are
/// not text (an inline graphic) are not paragraphs and are not counted.
static SwTextNode* lcl_nthBodyTextNode(SwDoc& rDoc, sal_Int32 nIndex)
{
    if (nIndex < 0)
        return nullptr;
    SwNodeIndex aIdx(rDoc.GetNodes(), rDoc.GetNodes().GetEndOfExtras().GetIndex());
    sal_Int32 nSeen = -1;
    SwContentNode* pNode = SwNodes::GoNext(&aIdx);
    while (pNode)
    {
        if (SwTextNode* pTextNode = pNode->GetTextNode())
        {
            if (++nSeen == nIndex)
                return pTextNode;
        }
        pNode = SwNodes::GoNext(&aIdx);
    }
    return nullptr;
}

/// Implements getCommandValues(".inspire:GetParagraphText?paragraph=N").
///
/// The cursor-free paragraph read the apply path proves identity with: the
/// Nth body paragraph's text, read off its own node, without moving the
/// view caret. `text` is the paragraph's own string, whole (see
/// SelectCaretParagraph on why there is no trailing return to strip), so
/// it compares directly against the export line the scan anchored.
/// Silence is never an
/// answer: an out-of-range index says `found: false`, so the caller can
/// tell "no such paragraph" from "empty paragraph" - and from a build that
/// never answers the command at all.
void GetParagraphText(tools::JsonWriter& rJsonWriter, SwDocShell* pDocShell,
                      const std::map<OUString, OUString>& rArguments)
{
    auto paragraphIt = rArguments.find(OUString::fromUtf8("paragraph"));
    const sal_Int32 nParagraph
        = paragraphIt == rArguments.end() ? -1 : paragraphIt->second.toInt32();
    rJsonWriter.put("paragraphIndex", nParagraph);
    SwDoc* pDoc = pDocShell ? pDocShell->GetDoc() : nullptr;
    SwTextNode* pTextNode = pDoc ? lcl_nthBodyTextNode(*pDoc, nParagraph) : nullptr;
    if (!pTextNode)
    {
        rJsonWriter.put("found", false);
        return;
    }
    rJsonWriter.put("found", true);
    const OUString aNodeText = pTextNode->GetText();
    // The paragraph's own string, whole: there is no trailing paragraph
    // return to strip (see SelectCaretParagraph), so this compares
    // directly against the export line the scan anchored.
    rJsonWriter.put("text", aNodeText);
}

/// Replaces one UTF-16 span inside the Nth body paragraph, without moving
/// the view caret.
///
/// The model-level half of the caret-relative `InsertSpanInCaretParagraph`:
/// the same span validation and the same one-REPLACE undo step, but the
/// target is resolved by count and the replace goes through a private
/// `SwPaM` - `SwXTextRange::DeleteAndInsert`'s own surgery (`DeleteAndJoin`
/// + `DocInsertStringSplitCR`, under one undo bracket) - so the user's
/// caret, selection and scroll position never move. That is what lets Apply
/// All correct a document without the caret sweeping through it; the client
/// moves the caret to the last change once, at the end.
///
/// `start`/`len` are the paragraph's own UTF-16 units, exactly as the
/// caret-relative variant names them; a span that cannot be expressed
/// exactly (out of bounds, or cutting a UTF-16 surrogate pair) is refused,
/// not clamped.
bool InsertSpanInParagraph(SwDocShell* pDocShell,
                           sal_Int32 nParagraph, sal_Int32 nStart, sal_Int32 nLen,
                           const OUString& rText)
{
    SwDoc* pDoc = pDocShell ? pDocShell->GetDoc() : nullptr;
    if (!pDoc)
        return false;
    SwTextNode* pTextNode = lcl_nthBodyTextNode(*pDoc, nParagraph);
    if (!pTextNode)
        return false;
    // The node's text is the whole paragraph (see SelectCaretParagraph);
    // a span may run to its very end.
    const OUString aNodeText = pTextNode->GetText();
    const sal_Int32 nTextLen = aNodeText.getLength();
    if (nStart < 0 || nLen <= 0 || nStart > nTextLen || nLen > nTextLen - nStart)
        return false;
    const auto bHighSurrogate = [](sal_Unicode c) {
        return c >= 0xD800 && c <= 0xDBFF;
    };
    if ((nStart > 0 && bHighSurrogate(aNodeText[nStart - 1]))
        || bHighSurrogate(aNodeText[nStart + nLen - 1]))
        return false;

    SwPaM aPam(*pTextNode, nStart);
    aPam.SetMark();
    aPam.GetPoint()->Assign(*pTextNode, nStart + nLen);

    UnoActionContext aAction(pDoc);
    pDoc->GetIDocumentUndoRedo().StartUndo(SwUndoId::REPLACE, nullptr);
    if (aPam.HasMark())
    {
        pDoc->getIDocumentContentOperations().DeleteAndJoin(
            aPam, SwDeleteFlags::ArtificialSelection);
    }
    SwUnoCursorHelper::DocInsertStringSplitCR(*pDoc, aPam, rText,
                                              /*bForceExpandHints*/ false);
    pDoc->GetIDocumentUndoRedo().EndUndo(SwUndoId::REPLACE, nullptr);

    // A doc-level write does not mark the document the way a keyboard edit
    // does: without this, `.uno:ModifiedStatus` never reports true, so the
    // app's change count never moves and closing the window after an
    // applied correction discards the edit without a save prompt — while
    // Save, which trusts the same status, sees a clean document. The
    // watermark and sort routes below call SetModified for the same
    // reason; the span write is the one that was missing it. Marked on
    // the doc shell rather than the view shell so it lands even when no
    // view shell is attached yet.
    pDocShell->SetModified();
    if (SwWrtShell* pWrtShell = pDocShell->GetWrtShell())
    {
        if (pWrtShell->GetLayout())
            pWrtShell->InvalidateWindows(pWrtShell->GetLayout()->getFrameArea());
        pWrtShell->CallChgLnk();
    }
    return true;
}

/// Puts the text in a *new* paragraph below the one the cursor sits in,
/// leaving that paragraph alone.
///
/// The other half of the choice every competitor ships - Word's "Insert below"
/// and Docs' Insert - and it needs the engine because there is no `.uno:` for
/// "split the paragraph here and write into the new one", and the caller cannot
/// position a Writer cursor from the client. Collapsing to the paragraph end,
/// splitting there and writing into the empty paragraph that follows is one
/// INSERT bracket, so ⌘Z takes the whole thing back at once.
///
/// With a multi-paragraph selection this lands below the paragraph holding the
/// selection's point, which is the honest reading of "below what I was looking
/// at" and the same place the replace path would have written.
bool InsertTextBelowParagraph(SwDocShell* pDocShell, const OUString& rText)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;
    SwTextNode* pTextNode = pWrtShell->GetCursor()->GetPoint()->GetNode().GetTextNode();
    if (!pTextNode)
        return false;
    // The paragraph's end position: the full text length (see
    // SelectCaretParagraph). Splitting here puts the new paragraph below
    // the whole of this one, not below all but its last character.
    const sal_Int32 nEnd = pTextNode->GetText().getLength();
    if (nEnd < 0)
        return false;

    pWrtShell->SetSelection(SwPaM(*pTextNode, nEnd));
    pWrtShell->StartUndo(SwUndoId::INSERT);
    pWrtShell->SplitNode();
    pWrtShell->Insert2(rText, /*bForceExpandHints*/ false);
    if (pWrtShell->GetLayout())
        pWrtShell->InvalidateWindows(pWrtShell->GetLayout()->getFrameArea());
    pWrtShell->CallChgLnk();
    pWrtShell->EndUndo(SwUndoId::INSERT);
    return true;
}

/// Implements postInspireCommand(".inspire:InsertText?text=…").
///
/// The literal-string write every agent needs. There is no `.uno:` for "insert
/// this string" - the existing shell methods are character/field/object inserts
/// - so the route is a direct shell call, under one undo step.
///
/// Two branches, and the selection is what splits them. With one, this is the
/// keyboard's own path: FN_INSERT_STRING goes SwWrtShell::InsertByWord ->
/// Insert, which on HasSelection() brackets REPLACE, deletes the selection and
/// inserts, so one ⌘Z reverses the whole replace and the undo entry reads
/// "Replace … with …". Without one, it stays exactly the caret write this
/// route has always been, under one INSERT bracket.
///
/// Why both rather than the one call this had: SwEditShell::Insert2 - the
/// method used for both cases before - writes at every shell cursor and leaves
/// a live selection standing. Insert2 does not stomp, Insert does, and the
/// stomp is the difference between a rewrite and a concatenation: an AI
/// "replace the selection" applied this way landed *after* the text it was
/// meant to supplant.
///
/// Repaint goes through InvalidateWindows (not AddPaintRect) because that is
/// what reaches the tiled canvas after a text mutation, exactly like the
/// footnote delete routes above.
///
/// The `scope` parameter picks which of the three targets the write gets, and
/// it is resolved before the branch below so every scope ends up going through
/// the same replace-or-insert path - one command, one undo step, whichever
/// target was asked for.
bool InsertTextAtSelection(SwDocShell* pDocShell, const std::map<OUString, OUString>& rArguments)
{
    SwWrtShell* pWrtShell = pDocShell->GetWrtShell();
    if (!pWrtShell)
        return false;

    auto it = rArguments.find(OUString::fromUtf8("text"));
    if (it == rArguments.end() || it->second.isEmpty())
        return false;
    const OUString aText = it->second;

    // `paragraph` + `start`/`len` address the span inside the Nth body
    // paragraph directly, without selecting anything on the view: the
    // apply path never moves the user's caret. It is the span write only;
    // without the span it is not a valid target and falls through to the
    // caret-relative behaviours below. Resolved here, before the scope
    // selection, so an addressed write never selects the caret paragraph.
    {
        auto paragraphIt = rArguments.find(OUString::fromUtf8("paragraph"));
        auto startIt = rArguments.find(OUString::fromUtf8("start"));
        auto lenIt = rArguments.find(OUString::fromUtf8("len"));
        if (paragraphIt != rArguments.end() && startIt != rArguments.end()
            && lenIt != rArguments.end())
        {
            return InsertSpanInParagraph(pDocShell, paragraphIt->second.toInt32(),
                                         startIt->second.toInt32(),
                                         lenIt->second.toInt32(), aText);
        }
    }

    // `scope=paragraph` widens the target from "whatever is selected" to "the
    // paragraph the cursor is in", which is what a paragraph-scoped ask was
    // generated from. Selecting first means the replace path below is unchanged
    // - and stays one undo step.
    // `scope` names the target, because one command is asked to mean four
    // different things. Absent (or `selection`) is the keyboard's behaviour:
    // replace a live selection, else write at the caret. `paragraph` selects the
    // caret paragraph first - a paragraph-scoped ask has no selection to
    // replace. `caret` collapses the selection and inserts, which is what an
    // additive action promises: without it, "insert the summary at the cursor"
    // pressed while a paragraph was selected overwrote that paragraph. `below`
    // leaves the source alone and writes into a new paragraph under it.
    auto scope = rArguments.find(OUString::fromUtf8("scope"));
    if (scope != rArguments.end())
    {
        if (scope->second == OUString::fromUtf8("paragraph"))
        {
            if (!SelectCaretParagraph(pWrtShell))
                return false;
        }
        else if (scope->second == OUString::fromUtf8("caret"))
        {
            pWrtShell->ClearMark();
        }
        else if (scope->second == OUString::fromUtf8("below"))
        {
            // Owns its undo bracket and repaint, so it returns rather than
            // falling through to the replace-or-insert path.
            return InsertTextBelowParagraph(pDocShell, aText);
        }
    }

    const auto repaint = [pWrtShell] {
        if (pWrtShell->GetLayout())
            pWrtShell->InvalidateWindows(pWrtShell->GetLayout()->getFrameArea());
        pWrtShell->CallChgLnk();
    };

    // `start`/`len` name a UTF-16 span inside the caret paragraph: the
    // range-safe correction write. Both must be present, and the target is
    // selected here so the ordinary replace path below carries it - one
    // command, one undo step, untouched runs kept.
    auto startIt = rArguments.find(OUString::fromUtf8("start"));
    auto lenIt = rArguments.find(OUString::fromUtf8("len"));
    if (startIt != rArguments.end() && lenIt != rArguments.end())
    {
        const sal_Int32 nStart = startIt->second.toInt32();
        const sal_Int32 nLen = lenIt->second.toInt32();
        if (!InsertSpanInCaretParagraph(pWrtShell, nStart, nLen))
            return false;
    }

    if (pWrtShell->HasSelection())
    {
        // Owns its StartAllAction / StartUndo(REPLACE) / EndUndo / EndAllAction.
        pWrtShell->Insert(aText);
        repaint();
    }
    else
    {
        pWrtShell->StartUndo(SwUndoId::INSERT);
        // Insert2 brackets its own StartAllAction/EndAllAction and writes at
        // every shell cursor; the extra invalidation is what the tiled canvas
        // needs.
        pWrtShell->Insert2(aText, /*bForceExpandHints*/ false);
        repaint();
        pWrtShell->EndUndo(SwUndoId::INSERT);
    }
    return true;
}

bool SwXTextDocument::postInspireCommand(std::string_view rCommand)
{
    using namespace std::string_view_literals;

    if (o3tl::starts_with(rCommand, ".inspire:SetFootnoteSettings"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return SetFootnoteSettings(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:DeleteFootnoteMark"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return DeleteFootnoteMark(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:DeleteAllFootnoteMarks"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return DeleteAllFootnoteMarks(m_pDocShell, aMap);
    }

    // The current-note routes: a mark's custom symbol and the footnote ⇄
    // endnote conversion. Both are SwEditShell::SetCurFootnote, the call the
    // engine's own insert dialog makes (insfnote.cxx Apply), so neither
    // needs a new model path - only a reachable seam.
    if (o3tl::starts_with(rCommand, ".inspire:SetFootnoteMark"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return SetFootnoteMark(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:SetFootnoteType"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return SetFootnoteType(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:Sort"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return ApplySort(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:SetNumberFormat"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return SetNumberFormat(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:SetWatermark"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return SetWatermark(m_pDocShell, aMap);
    }

    if (o3tl::starts_with(rCommand, ".inspire:InsertText"sv))
    {
        std::map<OUString, OUString> aMap
            = KitHelper::parseCommandParameters(OUString::fromUtf8(rCommand));
        return InsertTextAtSelection(m_pDocShell, aMap);
    }

    return false;
}

/* vim:set shiftwidth=4 softtabstop=4 expandtab: */
