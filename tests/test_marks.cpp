#include "marks.h"
#include "test_harness.h"

TEST(marks_accept_only_letters) {
  Marks marks;
  CHECK(marks.set('a', 10));
  CHECK(marks.set('z', 20));
  CHECK(!marks.set('A', 30));
  CHECK(!marks.set('1', 40));
  CHECK(!marks.set(' ', 50));
  CHECK_EQ(marks.all().size(), size_t{2});
}

TEST(marks_read_back_and_overwrite) {
  Marks marks;
  size_t where = 0;

  CHECK(!marks.get('a', where));

  marks.set('a', 100);
  CHECK(marks.get('a', where));
  CHECK_EQ(where, size_t{100});

  // Setting an existing mark moves it rather than adding a second one.
  marks.set('a', 200);
  CHECK(marks.get('a', where));
  CHECK_EQ(where, size_t{200});
  CHECK_EQ(marks.all().size(), size_t{1});
}

TEST(marks_report_the_letter_at_an_offset) {
  Marks marks;
  marks.set('b', 42);
  CHECK_EQ(marks.at(42), 'b');
  CHECK_EQ(marks.at(43), char{0});
}

TEST(jump_list_walks_back_and_forward) {
  JumpList jumps;
  size_t target = 0;

  // Nothing recorded yet.
  CHECK(!jumps.back(0, target));
  CHECK(!jumps.forward(target));

  // Jump from 0 to 100: the departure point is what gets recorded.
  jumps.push(0);

  CHECK(jumps.back(100, target));
  CHECK_EQ(target, size_t{0});

  // Stepping back had to record 100 so that forward() can return there.
  CHECK(jumps.forward(target));
  CHECK_EQ(target, size_t{100});

  CHECK(!jumps.forward(target)); // Already at the newest entry.

  CHECK(jumps.back(100, target));
  CHECK_EQ(target, size_t{0});
}

TEST(jump_list_keeps_one_entry_per_position) {
  JumpList jumps;
  jumps.push(10);
  jumps.push(20);
  jumps.push(10); // Already present: moves to the end, does not duplicate.

  CHECK_EQ(jumps.entries().size(), size_t{2});
  CHECK_EQ(jumps.entries()[0], size_t{20});
  CHECK_EQ(jumps.entries()[1], size_t{10});
}

TEST(jump_list_is_bounded) {
  JumpList jumps;
  for (size_t i = 0; i < JumpList::kMax + 50; ++i) {
    jumps.push(i);
  }
  CHECK_EQ(jumps.entries().size(), JumpList::kMax);

  // The oldest entries are the ones dropped.
  CHECK_EQ(jumps.entries().front(), size_t{50});
  CHECK_EQ(jumps.entries().back(), JumpList::kMax + 49);
}

TEST(jump_list_back_stops_at_the_oldest_entry) {
  JumpList jumps;
  jumps.push(10);
  jumps.push(20);

  size_t target = 0;
  CHECK(jumps.back(30, target));
  CHECK_EQ(target, size_t{20});
  CHECK(jumps.back(30, target));
  CHECK_EQ(target, size_t{10});
  CHECK(!jumps.back(30, target)); // Nothing older.
}
