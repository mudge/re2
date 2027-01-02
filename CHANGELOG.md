# Change Log
All notable changes to this project will be documented in this file. This
project adheres to [Semantic Versioning](http://semver.org/).

Older versions are detailed as [GitHub
releases](https://github.com/mudge/re2/releases) for this project.

## [3.0.0] - 2027-01-01
### Added
- Add RE2::Scanner#match to return the next match as an RE2::MatchData and
  RE2::Scanner#each_match to yield every remaining one, or return an
  Enumerator without a block. Unlike RE2::Scanner#scan, they give the whole
  match, its position within the text and any named groups, and work for
  patterns without capturing groups.

### Changed
- **Breaking:** RE2::Regexp#match, #partial_match and #full_match now always
  return an RE2::MatchData or nil. They used to return true or false if the
  pattern had no capturing groups or if asked for no submatches; they now
  return an RE2::MatchData containing only the whole match, or nil if there is
  no match. Use RE2::Regexp#match?, #partial_match? or #full_match? to ask only
  whether a pattern matches.

## [2.31.0] - 2026-12-31
### Added
- Accept the same startpos, endpos and anchor options as RE2::Regexp#match in
  RE2::Regexp#match? to check for a match within part of some text or with
  anchoring without extracting anything.

### Changed
- Only release the GVL for text of 4,096 bytes or more in RE2::Regexp#match,
  #match?, #full_match?, RE2.replace, RE2.global_replace, RE2.extract and
  RE2::Set#match. Releasing it takes longer than matching a short string so
  this makes matching short text two to five times faster, particularly when
  several threads are busy, but other threads can no longer run during such a
  match.
- Speed up RE2::Regexp#match by allocating the resulting RE2::MatchData
  directly.
- Speed up RE2::Scanner#scan and RE2::Regexp#scan by around 20% by matching
  directly instead of using RE2's FindAndConsumeN.

### Fixed
- Fix 86 "use of ANYARGS is deprecated" warnings when compiling the extension
  with Ruby 4.1.

## [2.30.0] - 2026-12-27
### Added
- Add support for Ruby 4.1 in precompiled, native gems.
- Provide content-addressable, precompiled gems for each supported version of
  Ruby alongside the existing native gems. These contain a single compiled
  extension so are roughly a fifth of the size and will be installed
  automatically by RubyGems 4.1+ and Bundler 4.1+. Older versions of RubyGems
  and Bundler will continue to use the existing native gems.

### Changed
- Upgrade the bundled version of RE2 to 2026-12-08.
- Upgrade the bundled version of Abseil to 20260817.0. Note this now requires
  GCC 10 or newer when compiling yourself.
- Require glibc 2.35+ for aarch64-linux-gnu, arm-linux-gnu, and
  x86_64-linux-gnu native gems (up from 2.29+). Users of older Linux
  distributions such as Debian 11, Ubuntu 20.04, Amazon Linux 2, and RHEL 9
  will need to compile the gem themselves.
- Compile the extension with Ruby's default optimisation flags, as some builds
  of Ruby (including those used for the native gems) do not set any for C++.

### Removed
- Remove support and native gems for Ruby 3.1.

### Fixed
- Fix crashes on Ruby 4.1+ if the garbage collector compacted the heap while
  another thread was in RE2::Regexp#match, #match?, #full_match?, RE2.replace,
  RE2.global_replace, RE2.extract or RE2::Set#match with a short string. Older
  versions of Ruby are still affected.
- Tell the garbage collector how much memory an RE2::Regexp and an
  RE2::MatchData use so that creating many of them in a loop no longer holds on
  to far more memory than needed before it runs.
- Fix RE2::MatchData and RE2::Scanner reading freed memory if Ruby replaced the
  buffer of the frozen string it was matched against after matching, e.g. by
  calling String#dedup on a frozen instance of a String subclass. It now stores
  byte offsets instead of pointers into the string. Thanks to @stanhu for
  reporting and contributing a fix for this.
- Fix memory leaks when a thread is interrupted (e.g. by Timeout or
  Thread#raise) during RE2::Regexp#match, RE2.replace, RE2.global_replace,
  RE2.extract or RE2::Set#match. Thanks to @stanhu for reporting and
  contributing a fix for these.
- Fix RE2::Set#add truncating its error message at the first null byte when
  rejecting a pattern.
- RE2::MatchData#match_length now only counts the characters in the match
  rather than counting from the start of the text twice, so it no longer slows
  down the further into non-ASCII text a match is.
- RE2::MatchData#post_match now shares the text's buffer like Ruby's own
  MatchData rather than copying the rest of the text, so repeatedly matching
  against the result no longer slows down as the text gets longer.

## [2.29.0] - 2026-11-09
### Added
- RE2::Regexp now implements ==, eql?, and hash like Ruby's own Regexp, so two
  regexps with the same pattern and options are equal and can be used as Hash
  keys or deduplicated with uniq.
- Add RE2::MatchData#byteoffset, #bytebegin, and #byteend to return the byte
  offsets of a match like Ruby's own MatchData. As RE2 works in bytes, these
  are cheaper than #offset, #begin, and #end which must count characters.
- RE2::MatchData now implements ==, eql?, and hash like Ruby's own MatchData,
  so two matches with the same regexp, text, and submatch offsets are equal and
  can be used as Hash keys or deduplicated with uniq.

### Fixed
- RE2::Regexp#=== now returns false if given anything other than a string or
  symbol rather than raising a TypeError, so an RE2::Regexp can be used in a
  case statement with mixed values like Ruby's own Regexp.
- RE2::Regexp#match?, #partial_match?, #full_match?, and #=~ now return false
  for nil, RE2::Regexp#match, #partial_match, and #full_match now return nil
  for nil, and all of them accept symbols like Ruby's own Regexp rather than
  raising a TypeError.
- RE2::Regexp no longer implements to_str as a compiled regular expression was
  never substitutable for a String and Ruby's own Regexp does not implement it.
  Previously, Ruby's String#match?, String#gsub, Regexp.new, etc. would
  silently convert an RE2::Regexp to its pattern and match it with Ruby's own
  engine instead of raising a TypeError, giving different results to RE2. Use
  RE2::Regexp#source if you need the pattern as a String. Thanks to @rkh for
  reporting this.

## [2.28.0] - 2026-09-28
### Changed
- Capturing group names are now always returned as UTF-8 strings (and symbols),
  even if the RE2::Regexp sets the utf8 option to false, as RE2 stores them
  internally as UTF-8.

### Fixed
- Fix a segmentation fault when calling RE2::Set#match after RE2::Set#compile
  has failed, e.g. if the patterns exceed max_mem. This now raises an
  RE2::Set::MatchError (or returns an empty array if the exception option is
  false) as if the set had not been compiled.
- Fix a use-after-free when re-initializing an RE2::Set while matching against
  it. RE2::Set objects can no longer be re-initialized.
- Fix a use-after-free when calling initialize_copy on an RE2::MatchData or
  RE2::Scanner with itself.
- Prevent an RE2::Regexp being re-initialized while its options are being
  parsed, which could replace the pattern of a frozen RE2::Regexp and leak
  memory.
- Symbol keys returned by RE2::MatchData#named_captures (with symbolize_names)
  and RE2::MatchData#deconstruct_keys can now be garbage collected, preventing
  unbounded memory growth when matching many different patterns. Non-ASCII
  capturing group names are also now returned as correctly encoded symbols.
- Always compile the extension with C++17, fixing builds with RubyInstaller
  4.0.5-1's ucrt64 toolchain.

## [2.27.0] - 2026-04-09
### Changed
- The Ruby Global VM Lock (GVL) will now be released while matching with an
  RE2::Regexp, compiled RE2::Set, and when replacing or extracting with
  RE2.replace, RE2.global_replace, and RE2.extract. This means work on other
  threads can continue while performing potentially expensive matches. Note
  this is not available on Windows due to Abseil's mutexes conflicting with
  Ruby's own mutexes for the GVL.
- To accommodate this, RE2::Regexp objects are now frozen on initialization and
  RE2::Set objects are frozen when compiled. Similarly, input strings and
  patterns are now frozen to prevent mutation during matching.
- The extension, RE2::Regexp, and RE2::Set are now marked as safe for use with
  Ractors.

## [2.26.2] - 2026-04-07
### Fixed
- Fix RE2::Scanner splitting multi-byte UTF-8 characters when advancing past
  zero-width matches.
- Fix memory leak in RE2.replace, RE2.global_replace, and RE2.extract when
  argument coercion raises an exception.
- Raise RangeError when startpos exceeds INT_MAX on older RE2 versions where
  Match() takes an int.

## [2.26.1] - 2026-04-04
### Fixed
- Allow startpos and endpos options over INT_MAX on 64-bit platforms.

## [2.26.0] - 2026-04-03
### Changed
- Return zero-length capturing groups (e.g. (a*)) as empty strings, not nil.
  RE2 distinguishes between the two (one is a re2::StringPiece with NULL data
  and the other a non-NULL re2::StringPiece with a size of 0) and aligns with
  the behaviour of Ruby's own Regexp. Unmatched optional groups (e.g. (a)?) are
  still nil. Note this may be a *breaking change* if you relied on zero-length
  capturing groups being nil.

### Fixed
- RE2::MatchData#pre_match and RE2::MatchData#post_match correctly returns
  strings when only matching a zero-length capturing group.

## [2.25.0] - 2026-03-31
### Added
- Add RE2.extract to expose RE2's Extract API which returns a given rewrite
  string with substitutions for a given text and matching pattern (non-matching
  portions are ignored).
- Add RE2::Regexp#names and RE2::MatchData#names to return an array of named
  capturing group names.
- Add RE2::MatchData#captures to return an array of matches.
- Add RE2::MatchData#named_captures to return a hash of named capturing group
  names (either as strings or symbols) to matches.
- Add RE2::Regexp#named_captures to return a hash of named capturing group
  names to match indexes (this is an alias to the existing
  RE2::Regexp#named_capturing_groups).
- Add RE2::MatchData#values_at to retrieve multiple matches at once by name or
  index.
- Add RE2::MatchData#pre_match and RE2::MatchData#post_match for retrieving the
  string before and after a match.
- Add RE2::MatchData#offset for fetching the beginning and end offset for a
  given match by name or index.
- Add RE2::MatchData#match_length for fetching the length of a match by name or
  index without allocating a new string.

### Changed
- Prefer the more idiomatic naming of RE2.replace, RE2.global_replace, and
  RE2.escape (though the old API of RE2.Replace, RE2.GlobalReplace, and
  RE2.QuoteMeta will continue to work).

## [2.24.0] - 2026-03-28
### Changed
- Upgrade the bundled version of Abseil to 20260107.1. Note this requires
  Windows 7 or later for the native Windows gem.

### Added
- Add ability to clone RE2::Regexp, RE2::MatchData, and RE2::Scanner objects
  with dup and clone (RE2::Set objects cannot be copied but will now raise an
  error).

### Fixed
- Calling methods on uninitialized RE2::Regexp, RE2::MatchData, RE2::Set, and
  RE2::Scanner objects will now raise a type error instead of crashing to match
  Ruby's own Regexp's behaviour.

## [2.23.0] - 2025-12-30
### Added
- Add support for Ruby 4.0 in precompiled, native gems.

## [2.22.0] - 2025-11-30
### Changed
- RE2::Set#add now includes the full error message from the underlying
  RE2 library if it fails rather than only the first 100 characters.
- Matching no longer allocates an RE2::MatchData object if there are no
  matches.
- Matching now better guards against integer overflows when specifying
  the number of matches.
- Be more defensive against allocations failing.

## [2.21.0] - 2025-11-10
### Fixed
- Fixed bugs in RE2::Scanner and RE2::MatchData after Ruby's GC compaction
  where references to string data would no longer be valid.

### Changed
- Strings given to RE2::Regexp#scan are now frozen (if they aren't already) so
  that mutating a string after creating an RE2::Scanner does not affect its
  matches.
- Upgrade the bundled version of RE2 to 2025-11-05.

## [2.20.0] - 2025-09-26
### Removed
- Compilation on macOS now targets macOS 10.14 so older versions of macOS are
  no longer supported.
- Remove support and native gems for Ruby 2.6, 2.7, and 3.0 (as it accounts
  for less than 1% of downloads in the past 60 days).
- Remove native gems for 32-bit platforms, specifically x86-linux-gnu,
  x86-linux-musl, and x86-mingw32.

### Changed
- Upgrade the bundled version of Abseil to 20250814.1. Note this now requires
  a C++17 compiler.
- Upgrade the bundled version of RE2 to 2025-08-12. Note this now requires
  a C++17 compiler.

## [2.19.1] - 2025-11-11
### Changed
- Backport GC compaction fixes and string freezing inside RE2::Scanner from
  2.21.0 for users of Ruby older than 3.1.

## [2.19.0] - 2025-08-07
### Changed
- Upgrade the bundled version of RE2 to 2025-08-05. Note this now requires
  CMake 3.22 or newer when compiling yourself.

## [2.18.0] - 2025-08-03
### Changed
- Upgrade the bundled version of RE2 to 2025-07-22.

## [2.17.0] - 2025-07-18
### Changed
- Upgrade the bundled version of RE2 to 2025-07-17.

## [2.16.0] - 2025-06-27
### Changed
- Upgrade the bundled version of RE2 to 2025-06-26b.
- Upgrade the bundled version of Abseil to 20250127.1.

### Added
- Added `RE2::Set#size` to return the number of patterns in a set.

## [2.15.0] - 2025-01-06
### Added
- Add support for Ruby 3.4 in precompiled, native gems.
- Restored support for Ruby 2.6, 2.7, and 3.0 after dropping them in
  2.15.0.rc1.

### Changed
- Provide separate precompiled, native gems for GNU and Musl.
- Require glibc 2.29+ for x86-linux-gnu and x86_64-linux-gnu (and recommend
  RubyGems 3.3.22+ and Bundler 2.3.21+).

## [2.15.0.rc1] - 2024-12-16
### Added
- Add support for Ruby 3.4.0-rc1 in precompiled, native gems.

### Changed
- Provide separate precompiled, native gems for GNU and Musl.
- Require glibc 2.29+ for x86-linux-gnu and x86_64-linux-gnu (and recommend
  RubyGems 3.3.22+ and Bundler 2.3.21+).

### Removed
- Drop support for Ruby versions older than 3.1 as they do not ship with a
  version of RubyGems new enough to handle the new Musl gems.

## [2.14.0] - 2024-08-02
### Changed
- Upgrade the bundled version of Abseil to 20240722.0, removing the need to
  patch it for CMake 3.30.0.

## [2.13.2] - 2024-07-16
### Fixed
- Patch the bundled Abseil to work with CMake 3.30.0.

## [2.13.1] - 2024-07-01
### Changed
- Upgrade the bundled version of RE2 to 2024-07-02.

## [2.13.0] - 2024-06-30
### Changed
- Upgrade the bundled version of RE2 to 2024-07-01.

## [2.12.0] - 2024-06-02
### Changed
- Upgrade the bundled version of RE2 to 2024-06-01.
- Upgrade MiniPortile to 2.8.7.

## [2.11.0] - 2024-04-30
### Changed
- Upgrade the bundled version of RE2 to 2024-05-01.

## [2.10.0] - 2024-04-01
### Changed
- Upgrade the bundled version of RE2 to 2024-04-01.
- Refactor how we statically link RE2 into the gem to also include any
  preprocessor and compiler flags specified by its pkg-config file.
- Ensure the gem compiles when frozen strings are enabled.

## [2.9.0] - 2024-02-29
### Changed
- Upgrade the bundled version of RE2 to 2024-03-01.
- Upgrade the bundled version of Abseil to 20240116.1.

## [2.8.0] - 2024-01-31
### Changed
- Upgrade the bundled version of RE2 to 2024-02-01.
- Upgrade the bundled version of Abseil to 20240116.0.

## [2.7.0] - 2024-01-20
### Added
- Support strings with null bytes as patterns and input throughout the library.
  Note this means strings with null bytes will no longer be truncated at the
  first null byte. Thanks to @manueljacob for reporting this bug.

## [2.6.0] - 2023-12-27
### Added
- Add precompiled native gem for Ruby 3.3.0.

## [2.6.0.rc1] - 2023-12-13
### Added
- Add precompiled native gem for Ruby 3.3.0-rc1.

## [2.5.0] - 2023-12-05
### Added
- Add a new matching interface that more closely resembles the underlying RE2
  library's: `RE2::Regexp#full_match?`, `RE2::Regexp#partial_match?` for
  matching without extracting submatches and `RE2::Regexp#full_match` and
  `RE2::Regexp#partial_match` for extracting submatches. The latter two are
  built on the existing `RE2::Regexp#match` method which now exposes more of
  RE2's general matching interface by accepting new `anchor`, `startpos` and
  `endpos` (where supported) arguments.

### Changed
- Overhaul much of the documentation to better explain the library and more
  closely match the underlying RE2 library's interface, primarily promoting
  the new full and partial matching APIs.
- Remove workarounds for building Abseil on Windows now that pkgconf 2.1.0 has
  been released.

## [2.4.3] - 2023-11-22
### Fixed
- Restore support for compiling the gem with gcc 7.3 (as used on Amazon Linux
  2), fixing the "non-trivial designated initializers not supported" error
  introduced in version 2.4.0. Thanks to @stanhu for reporting this bug.

## [2.4.2] - 2023-11-17
### Changed
- Improve the reported consuming memory size of RE2::Regexp, RE2::Set and
  RE2::Scanner objects.

## [2.4.1] - 2023-11-12
### Changed
- Improve the reported consuming memory size of RE2::MatchData objects. Thanks
  to @byroot again for suggesting a better way to calculate this.

## [2.4.0] - 2023-11-11
### Added
- Improve garbage collection and support compaction in newer versions of Ruby.
  Thanks to @byroot for contributing this by switching to Ruby's TypedData API.

### Changed
- No longer needlessly return copies of frozen strings passed to
  `RE2::Regexp#match` and return the original instead.

## [2.3.0] - 2023-10-31
### Changed
- Upgrade the bundled version of RE2 to 2023-11-01.

## [2.2.0] - 2023-10-23
### Changed
- Upgrade the bundled version of Abseil to 20230802.1.
- Upgrade MiniPortile to 2.8.5 which significantly reduces the size of the
  precompiled native gems due to its switch to build Abseil in Release mode.

## [2.1.3] - 2023-09-23
### Fixed
- Fixed memory leaks reported by
  [ruby_memcheck](https://github.com/Shopify/ruby_memcheck) when rewinding an
  `RE2::Scanner` and when passing invalid input to `RE2::Regexp#scan`,
  `RE2::Regexp#initialize`, `RE2.Replace`, `RE2.GlobalReplace` and
  `RE2::Set#add`. Thanks to @peterzhu2118 for maintaining ruby_memcheck and
  their assistance in finding the source of these leaks.

## [2.1.2] - 2023-09-20
### Fixed
- Removed use of a C++17 extension from the gem to restore support for users
  compiling against system libraries with older C compilers.

## [2.1.1] - 2023-09-18
### Fixed
- Worked around a deprecation warning re the use of ANYARGS when compiling
  against recent Ruby versions.

### Changed
- Various internal C++ style improvements to reduce unnecessary memory usage
  when accessing named capturing groups.

## [2.1.0] - 2023-09-16
### Fixed
- As RE2 only supports UTF-8 and ISO-8859-1 encodings, fix an inconsistency
  when using string patterns with `RE2.Replace` and `RE2.GlobalReplace` where
  the result would match the encoding of the pattern rather than UTF-8 which is
  what RE2 will use. This behaviour and limitation is now documented on all
  APIs that produce string results.

### Added
- The `RE2::Set` API now accepts anything that can be coerced to a string where
  previously only strings were permitted, e.g. `RE2::Set#add`,
  `RE2::Set#match`.
- Added the licences of all vendored dependencies: RE2 and Abseil.
- Document the behaviour of `RE2::Regexp#match` when given a pattern with no
  capturing groups: it will return true or false whether there was a match or
  not rather than a `RE2::MatchData` instance.

## [2.0.0] - 2023-09-13
### Added
- The gem now comes bundled with the underlying RE2 library and its dependency,
  Abseil. Installing the gem will compile those dependencies automatically. As
  this can take a while, precompiled native gems are available for Linux,
  Windows and macOS. (Thanks to Stan Hu for contributing this.)

### Changed
- By default, the gem will use its own bundled version of RE2 rather than
  looking for the library on the system. To opt back into that behaviour, pass
  `--enable-system-libraries` when installing. (Thanks to Stan Hu for
  contributing this.)

### Removed
- Due to the new dependency on MiniPortile2, the gem no longer supports Ruby
  versions older than 2.6.

## [2.0.0.beta2] - 2023-09-10
### Added
- Restored support for Ruby 2.6.

### Changed
- Upgraded the vendored version of RE2 to 2023-09-01.

### Fixed
- When using the Ruby platform gem (skipping the precompiled, native gems) and
  opting out of the vendored dependencies in favour of a system install of
  RE2 with `--enable-system-libraries`, the gem will now compile correctly
  against the library if it is installed in Ruby's `exec_prefix` directory.
  (Thanks to Stan Hu.)

## [2.0.0.beta1] - 2023-09-08
### Added
- The gem now comes bundled with the underlying RE2 library and its dependency,
  Abseil. Installing the gem will compile those dependencies automatically. As
  this can take a while, precompiled native gems are available for Linux,
  Windows and macOS. (Thanks to Stan Hu for contributing this.)

### Changed
- By default, the gem will use its own bundled version of RE2 rather than
  looking for the library on the system. To opt back into that behaviour, pass
  `--enable-system-libraries` when installing. (Thanks to Stan Hu for
  contributing this.)

### Removed
- Due to the new dependency on MiniPortile2, the gem no longer supports Ruby
  versions older than 2.7.

## [1.7.0] - 2023-07-04
### Added
- Added support for libre2.11 (thanks to Stan Hu for contributing this).

## [1.6.0] - 2022-10-22
### Added
- Added RE2::MatchData#deconstruct and RE2::MatchData#deconstruct_keys so they
  can be used with Ruby pattern matching.

## [1.5.0] - 2022-10-16
### Added
- Added RE2::Set for simultaneously searching a collection of patterns.

## [1.4.0] - 2021-03-29
### Fixed
- Fixed a crash when using RE2::Scanner#scan with an invalid regular expression
  (thanks to Sergio Medina for reporting this).
- Fixed RE2::Regexp#match raising a NoMemoryError instead of an ArgumentError
  when given a negative number of matches.

## [1.3.0] - 2021-03-12
### Added
- Add Homebrew's prefix on Apple Silicon and /usr as fallback locations
  searched when looking for the underlying re2 library if not found in
  /usr/local.

## [1.2.0] - 2020-04-18
### Changed
- Stop using the now-deprecated utf8 API and re-implement it in terms of the
  encoding API in order to support both existing and upcoming releases of re2.

## [1.1.1] - 2017-07-24
### Fixed
- Ensure that any compilers passed via the CC and CXX environment variables are
  used throughout the compilation process including both the final Makefile and
  any preceding checks.

## [1.1.0] - 2017-07-23
### Fixed
- Fixed RE2::Scanner not advancing when calling scan with an empty pattern or
  pattern with empty capturing groups (thanks to Stan Hu for reporting this).

### Added
- Added eof? to RE2::Scanner to detect when the input has been fully consumed by
  matches (used internally by the fixed scan).
- Added support for specifying the C and C++ compiler using the standard CC and
  CXX environment variables when installing the gem.

## [1.0.0] - 2016-11-14
### Added
- Added support for versions of the underlying re2 library that require C++11
  compiler support.

## [0.7.0] - 2015-01-25
### Added
- Added RE2::MatchData#begin and RE2::MatchData#end for finding the offset of
  matches in your searches.

## [0.6.1] - 2014-10-25
### Fixed
- Fix crash when non-strings are passed to match.

## [0.6.0] - 2014-02-01
### Added
- Added RE2::Regexp#scan which returns a new RE2::Scanner instance for
  incrementally scanning a string for matches.

### Removed
- Methods that altered strings in place are gone: re2_sub! and re2_gsub!

### Changed
- RE2.Replace and RE2.GlobalReplace now return new strings rather than modifying
  their input.

### Fixed
- In Ruby 1.9.2 and later, re2 will now set the correct encoding for strings.

[3.0.0]: https://github.com/mudge/re2/releases/tag/v3.0.0
[2.31.0]: https://github.com/mudge/re2/releases/tag/v2.31.0
[2.30.0]: https://github.com/mudge/re2/releases/tag/v2.30.0
[2.29.0]: https://github.com/mudge/re2/releases/tag/v2.29.0
[2.28.0]: https://github.com/mudge/re2/releases/tag/v2.28.0
[2.27.0]: https://github.com/mudge/re2/releases/tag/v2.27.0
[2.26.2]: https://github.com/mudge/re2/releases/tag/v2.26.2
[2.26.1]: https://github.com/mudge/re2/releases/tag/v2.26.1
[2.26.0]: https://github.com/mudge/re2/releases/tag/v2.26.0
[2.25.0]: https://github.com/mudge/re2/releases/tag/v2.25.0
[2.24.0]: https://github.com/mudge/re2/releases/tag/v2.24.0
[2.23.0]: https://github.com/mudge/re2/releases/tag/v2.23.0
[2.22.0]: https://github.com/mudge/re2/releases/tag/v2.22.0
[2.21.0]: https://github.com/mudge/re2/releases/tag/v2.21.0
[2.20.0]: https://github.com/mudge/re2/releases/tag/v2.20.0
[2.19.1]: https://github.com/mudge/re2/releases/tag/v2.19.1
[2.19.0]: https://github.com/mudge/re2/releases/tag/v2.19.0
[2.18.0]: https://github.com/mudge/re2/releases/tag/v2.18.0
[2.17.0]: https://github.com/mudge/re2/releases/tag/v2.17.0
[2.16.0]: https://github.com/mudge/re2/releases/tag/v2.16.0
[2.15.0]: https://github.com/mudge/re2/releases/tag/v2.15.0
[2.15.0.rc1]: https://github.com/mudge/re2/releases/tag/v2.15.0.rc1
[2.14.0]: https://github.com/mudge/re2/releases/tag/v2.14.0
[2.13.2]: https://github.com/mudge/re2/releases/tag/v2.13.2
[2.13.1]: https://github.com/mudge/re2/releases/tag/v2.13.1
[2.13.0]: https://github.com/mudge/re2/releases/tag/v2.13.0
[2.12.0]: https://github.com/mudge/re2/releases/tag/v2.12.0
[2.11.0]: https://github.com/mudge/re2/releases/tag/v2.11.0
[2.10.0]: https://github.com/mudge/re2/releases/tag/v2.10.0
[2.9.0]: https://github.com/mudge/re2/releases/tag/v2.9.0
[2.8.0]: https://github.com/mudge/re2/releases/tag/v2.8.0
[2.7.0]: https://github.com/mudge/re2/releases/tag/v2.7.0
[2.6.0]: https://github.com/mudge/re2/releases/tag/v2.6.0
[2.6.0.rc1]: https://github.com/mudge/re2/releases/tag/v2.6.0.rc1
[2.5.0]: https://github.com/mudge/re2/releases/tag/v2.5.0
[2.4.3]: https://github.com/mudge/re2/releases/tag/v2.4.3
[2.4.2]: https://github.com/mudge/re2/releases/tag/v2.4.2
[2.4.1]: https://github.com/mudge/re2/releases/tag/v2.4.1
[2.4.0]: https://github.com/mudge/re2/releases/tag/v2.4.0
[2.3.0]: https://github.com/mudge/re2/releases/tag/v2.3.0
[2.2.0]: https://github.com/mudge/re2/releases/tag/v2.2.0
[2.1.3]: https://github.com/mudge/re2/releases/tag/v2.1.3
[2.1.2]: https://github.com/mudge/re2/releases/tag/v2.1.2
[2.1.1]: https://github.com/mudge/re2/releases/tag/v2.1.1
[2.1.0]: https://github.com/mudge/re2/releases/tag/v2.1.0
[2.0.0]: https://github.com/mudge/re2/releases/tag/v2.0.0
[2.0.0.beta2]: https://github.com/mudge/re2/releases/tag/v2.0.0.beta2
[2.0.0.beta1]: https://github.com/mudge/re2/releases/tag/v2.0.0.beta1
[1.7.0]: https://github.com/mudge/re2/releases/tag/v1.7.0
[1.6.0]: https://github.com/mudge/re2/releases/tag/v1.6.0
[1.5.0]: https://github.com/mudge/re2/releases/tag/v1.5.0
[1.4.0]: https://github.com/mudge/re2/releases/tag/v1.4.0
[1.3.0]: https://github.com/mudge/re2/releases/tag/v1.3.0
[1.2.0]: https://github.com/mudge/re2/releases/tag/v1.2.0
[1.1.1]: https://github.com/mudge/re2/releases/tag/v1.1.1
[1.1.0]: https://github.com/mudge/re2/releases/tag/v1.1.0
[1.0.0]: https://github.com/mudge/re2/releases/tag/v1.0.0
[0.7.0]: https://github.com/mudge/re2/releases/tag/v0.7.0
[0.6.0]: https://github.com/mudge/re2/releases/tag/v0.6.0
