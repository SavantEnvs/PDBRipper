// libFuzzer harness for PDBRipper's console pipeline (console_source/main_console.cpp):
//   QWinPDB::loadFromFile(<pdb>) -> PDBProcess(TYPE_IMPORT).process() (getStats)
//                                -> PDBProcess(TYPE_EXPORT).process() (handleExport -> file)
// The PDB is read through mayhem/fakedia/dia2.h, an in-process stand-in for Microsoft's closed
// msdia140.dll that decodes the file as a serialized DIA symbol tree (format documented there).
//
// Input: byte 0 selects the pdbripperc options (-c -f -l, -s/-a, -i/-n/-d, -p/-x), the rest is the
// file handed to loadFromFile. Each input gets a fresh QWinPDB and fresh scratch files; the only
// state kept across inputs is the message handler (read-only) and the fake DIA tables, which
// loadDataFromPdb rebuilds from scratch for every input.
#include <QtGlobal>
#include <QString>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>

#include "pdbprocess.h"
#include "mayhem_options.h"

static void quietHandler(QtMsgType type, const QMessageLogContext &, const QString &msg)
{
    if (type == QtFatalMsg) {
        fprintf(stderr, "qFatal: %s\n", msg.toLocal8Bit().constData());
        abort();
    }
}

static QString scratchFile(const char *tag)
{
    const char *dir = getenv("TMPDIR");
    if (!dir || !*dir) dir = "/tmp";
    QByteArray tmpl = QByteArray(dir) + "/pdbripper-" + tag + "-XXXXXX";
    int fd = mkstemp(tmpl.data());
    if (fd < 0) abort();
    close(fd);
    return QString::fromLocal8Bit(tmpl);
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static bool init = false;
    if (!init) {
        qInstallMessageHandler(quietHandler);
        init = true;
    }
    if (size < 1) return -1;

    QString sIn = scratchFile("in");
    QString sOut = scratchFile("out");
    FILE *f = fopen(sIn.toLocal8Bit().constData(), "wb");
    if (!f) abort();
    fwrite(data + 1, 1, size - 1, f);
    fclose(f);

    PDBProcess::PDBDATA pdbData = {};
    pdbData.pWinPDB = new QWinPDB;
    mayhem_apply_options(data[0], &pdbData.handleOptions);
    pdbData.handleOptions.sResultFileName = sOut;

    if (pdbData.pWinPDB->loadFromFile(sIn)) {
        {
            PDBProcess pdbProcess(nullptr, &pdbData, PDBProcess::TYPE_IMPORT);
            pdbProcess.process();
        }
        {
            PDBProcess pdbProcess(nullptr, &pdbData, PDBProcess::TYPE_EXPORT);
            pdbProcess.process();
        }
    }

    delete pdbData.pWinPDB;
    unlink(sIn.toLocal8Bit().constData());
    unlink(sOut.toLocal8Bit().constData());
    return 0;
}
