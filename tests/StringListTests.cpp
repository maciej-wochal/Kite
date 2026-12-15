#include <Kite/Core.h>

#include "TestAssert.h"

int main()
{
    StringList list = {"Apple", "Banana", "Apple", "Orange", "Apple"};

    // indexOf
    assert(list.indexOf("Apple") == 0);
    assert(list.indexOf("Apple", 1) == 2);
    assert(list.indexOf("Missing") == StringList::npos);
    assert(list.indexOf("Apple", 100) == StringList::npos);

    // value
    assert(list.value(0) == "Apple");
    assert(list.value(1) == "Banana");
    assert(list.value(100).isEmpty());
    assert(list.value(100, "Default") == "Default");

    // count
    assert(list.count("Apple") == 3);
    assert(list.count("Banana") == 1);
    assert(list.count("Missing") == 0);

    // removeOne
    assert(list.removeOne("Apple"));
    assert(list.count("Apple") == 2);
    assert(!list.removeOne("Missing"));

    // removeAll
    assert(list.removeAll("Apple") == 2);
    assert(list.count("Apple") == 0);
    assert(list.size() == 2);

    // swap
    StringList other = {"Kiwi", "Mango"};
    list.swap(other);

    assert(list.size() == 2);
    assert(list[0] == "Kiwi");
    assert(other.size() == 2);
    assert(other[0] == "Banana");

    // Puste listy
    StringList empty;
    assert(empty.indexOf("Test") == StringList::npos);
    assert(empty.count("Test") == 0);
    assert(empty.removeAll("Test") == 0);
    assert(!empty.removeOne("Test"));

    // filter, sort, removeDuplicates, takeFirst/takeLast, operatory
    StringList items = {"banana", "Apple", "cherry", "Apple", "apricot"};
    assert(items.removeDuplicates() == 1);
    assert(items.size() == 4);

    StringList filtered = items.filter("ap", false);
    assert(filtered.size() == 2);
    assert(filtered[0] == "Apple");
    assert(filtered[1] == "apricot");

    items.sort(false);
    assert(items == (StringList{"Apple", "apricot", "banana", "cherry"}));

    assert(items.takeFirst() == "Apple");
    assert(items.takeLast() == "cherry");
    assert(items.size() == 2);

    StringList combined = (StringList{"One"} << "Two") + StringList{"Three"};
    assert(combined.size() == 3);
    assert(combined.join("-") == "One-Two-Three");

    const StringList ordered{"one", "two", "three", "four", "five"};
    assert(ordered.reversed() == (StringList{"five", "four", "three", "two", "one"}));
    assert(ordered.reversedView().toList() == (StringList{"five", "four", "three", "two", "one"}));
    assert(ordered.view().skipFirst(1).skipLast(1).reversed().toList() == (StringList{"four", "three", "two"}));
    assert(ordered.reversedView().skipFirst(1).first(2).toList() == (StringList{"four", "three"}));
    assert(ordered.view().last(2).join("-") == "four-five");

    // CaseSensitivity w StringList
    StringList mixed{"Alpha", "Beta", "alpha", "Gamma"};
    assert(mixed.length() == 4);
    assert(mixed.contains("BETA", CaseInsensitive));
    assert(!mixed.contains("BETA", CaseSensitive));
    assert(mixed.indexOf("ALPHA", 1, CaseInsensitive) == 2);
    assert(mixed.lastIndexOf("ALPHA", CaseInsensitive) == 2);
    assert(mixed.filter("AL", CaseInsensitive).size() == 2);
    mixed.sort(CaseInsensitive);
    assert(mixed.first() == "Alpha" && mixed.last() == "Gamma");

    // StringViewList -> StringList conversion and replaceInStrings
    const String csvLine("one,two,one");
    const StringViewList views = csvLine.splitView(',');
    StringList fromViews = views;
    assert(fromViews == (StringList{"one", "two", "one"}));
    assert(views.toStringList() == fromViews);

    fromViews.replaceInStrings("ONE", "uno", CaseInsensitive);
    assert(fromViews == (StringList{"uno", "two", "uno"}));

    return 0;
}
