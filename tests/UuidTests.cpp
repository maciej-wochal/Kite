#include <Kite/Core.h>

#include "TestAssert.h"

int main()
{
    Uuid nullId;
    assert(nullId.isNull());
    assert(nullId.toString() == "00000000-0000-0000-0000-000000000000");

    Uuid u1 = Uuid::createUuid();
    Uuid u2 = Uuid::createUuid();
    assert(!u1.isNull());
    assert(u1 != u2);
    assert(u1.toString().size() == 36);
    assert(u1.toString(Uuid::WithBraces).size() == 38);
    assert(u1.toString(Uuid::Id128).size() == 32);

    // Version 4 (character at index 14 == '4')
    assert(u1.toString()[14] == '4');

    // Parsing with braces, without braces, and with urn:uuid: prefix
    assert(Uuid::fromString(u1.toString()) == u1);
    assert(Uuid::fromString(u1.toString(Uuid::WithBraces)) == u1);
    assert(Uuid::fromString("urn:uuid:" + u1.toString()) == u1);
    assert(Uuid::fromString("not-a-uuid").isNull());

    // ByteArray, RFC 4122, and std::hash<Kite::Uuid>
    const ByteArray rawUuid = u1.toByteArray();
    assert(rawUuid.size() == 16);
    assert(Uuid::fromByteArray(rawUuid) == u1);

    const ByteArray rfcBytes = u1.toRfc4122();
    assert(rfcBytes.size() == 16);
    assert(rfcBytes == rawUuid);
    assert(Uuid::fromRfc4122(rfcBytes) == u1);
    assert(Uuid::fromRfc4122(ByteArrayView("short")).isNull());
    assert(Uuid::fromRfc4122(ByteArrayView()).isNull());

    Set<Uuid> idSet{u1, u2, u1};
    assert(idSet.size() == 2 && idSet.contains(u1));

    return 0;
}
