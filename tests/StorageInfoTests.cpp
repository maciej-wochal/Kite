#include <Kite/Core.h>

#include "TestAssert.h"

int main()
{
    const StorageInfo root = StorageInfo::root();
    assert(root.isValid());
    assert(root.isReady());
    assert(!root.rootPath().isEmpty());
    assert(root.bytesTotal() > 0);
    assert(root.bytesAvailable() >= 0);
    assert(root.bytesFree() >= root.bytesAvailable());

    const StorageInfo tempStorage(Dir::tempPath());
    assert(tempStorage.isValid());
    assert(tempStorage.bytesTotal() > 0);

    const auto volumes = StorageInfo::mountedVolumes();
    assert(!volumes.empty());

    return 0;
}
