// pdbripper_cli: console_source/main_console.cpp's pipeline as a Linux CLI (without the -t
// QStaticPDB branch, whose sources are not in the repo), reading PDBs through mayhem/fakedia.
//   pdbripper_cli <file> -o <out> [-c] [-f] [-l] [-s|-a] [-i|-n|-d] [-p|-x]
#include <QCoreApplication>
#include <QCommandLineParser>
#include <cstdio>

#include "pdbprocess.h"

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addPositionalArgument("file", "The file to open.");
    QCommandLineOption clOutputFile(QStringList() << "o" << "outputfile", "Output file<path>.", "path");
    QCommandLineOption clShowComments(QStringList() << "c", "Show comments.");
    QCommandLineOption clFixTypes(QStringList() << "f", "Fix types.");
    QCommandLineOption clAddAlignment(QStringList() << "l", "Add alignment.");
    QCommandLineOption clFixOffsetsStructs(QStringList() << "s", "Fix offsets(structs and unions).");
    QCommandLineOption clFixOffsetsAll(QStringList() << "a", "Fix offsets(all).");
    QCommandLineOption clSortById(QStringList() << "i", "Sort by ID.");
    QCommandLineOption clSortByName(QStringList() << "n", "Sort by name.");
    QCommandLineOption clSortByDeps(QStringList() << "d", "Sort by dependencies.");
    QCommandLineOption clExportCpp(QStringList() << "p", "Export C++.");
    QCommandLineOption clExportXntsv(QStringList() << "x", "Export XNTSV.");
    for (auto *o : {&clOutputFile, &clShowComments, &clFixTypes, &clAddAlignment, &clFixOffsetsStructs, &clFixOffsetsAll, &clSortById,
                    &clSortByName, &clSortByDeps, &clExportCpp, &clExportXntsv})
        parser.addOption(*o);
    parser.process(app);

    PDBProcess::PDBDATA pdbData = {};
    pdbData.pWinPDB = new QWinPDB;
    pdbData.handleOptions.bAddAlignment = parser.isSet(clAddAlignment);
    pdbData.handleOptions.bFixTypes = parser.isSet(clFixTypes);
    pdbData.handleOptions.bShowComments = parser.isSet(clShowComments);
    pdbData.handleOptions.fixOffsets = parser.isSet(clFixOffsetsStructs) ? QWinPDB::FO_STRUCTSANDUNIONS
                                       : parser.isSet(clFixOffsetsAll)   ? QWinPDB::FO_ALL
                                                                         : QWinPDB::FO_NO;
    pdbData.handleOptions.sortType = parser.isSet(clSortById)     ? QWinPDB::ST_ID
                                     : parser.isSet(clSortByName) ? QWinPDB::ST_NAME
                                     : parser.isSet(clSortByDeps) ? QWinPDB::ST_DEP
                                                                  : QWinPDB::ST_NO;
    pdbData.handleOptions.exportType = parser.isSet(clExportXntsv) ? QWinPDB::ET_XNTSV : QWinPDB::ET_CPLUSPLUS;
    pdbData.handleOptions.sResultFileName = parser.value(clOutputFile);

    QStringList files = parser.positionalArguments();
    if (files.isEmpty()) {
        fprintf(stderr, "usage: pdbripper_cli <file> -o <out> [options]\n");
        return 2;
    }
    if (!pdbData.pWinPDB->loadFromFile(files.at(0))) {
        fprintf(stderr, "Cannot open file: %s\n", qPrintable(files.at(0)));
        return 1;
    }
    {
        PDBProcess pdbProcess(nullptr, &pdbData, PDBProcess::TYPE_IMPORT);
        pdbProcess.process();
    }
    {
        PDBProcess pdbProcess(nullptr, &pdbData, PDBProcess::TYPE_EXPORT);
        pdbProcess.process();
    }
    printf("symbols: %d\n", (int)pdbData.stats.listSymbols.count());
    return 0;
}
