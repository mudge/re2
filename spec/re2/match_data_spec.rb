# frozen_string_literal: true

require 'objspace'

RSpec.describe RE2::MatchData do
  it "reports a larger consuming memory size when it has more matches" do
    matches1 = RE2::Regexp.new('w(o)').match('woo')
    matches2 = RE2::Regexp.new('w(o)(o)').match('woo')

    expect(ObjectSpace.memsize_of(matches1)).to be < ObjectSpace.memsize_of(matches2)
  end

  describe "#dup" do
    it "returns a copy of the match data" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("123 456")
      copy = md.dup

      expect(copy.to_a).to eq(["123 456", "123", "456"])
    end

    it "returns a different object" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("123 456")
      copy = md.dup

      expect(copy).to_not equal(md)
    end

    it "preserves the original string" do
      str = "bob 123"
      md = RE2::Regexp.new('(\d+)').match(str)
      copy = md.dup

      expect(copy.string).to equal(str)
    end

    it "preserves the original regexp" do
      re = RE2::Regexp.new('(\d+)')
      md = re.match("123")
      copy = md.dup

      expect(copy.regexp).to equal(re)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.dup }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#clone" do
    it "returns a copy of the match data" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("123 456")
      copy = md.clone

      expect(copy.to_a).to eq(["123 456", "123", "456"])
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.clone }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#initialize_copy" do
    it "is a no-op when the source is the same object" do
      md = RE2::Regexp.new('(\d+)').match("123")
      md.send(:initialize_copy, md)

      expect(md.to_a).to eq(["123", "123"])
    end

    it "replaces the contents of an existing match data" do
      md = RE2::Regexp.new('(\d+)').match("123")
      other = RE2::Regexp.new('(\w+) (\w+)').match("one two")
      md.send(:initialize_copy, other)

      expect(md.to_a).to eq(["one two", "one", "two"])
    end

    it "copes with being called while looking up a match by name", :aggregate_failures do
      md = RE2::Regexp.new('(?P<a>x)(?P<b>y)').match("xy")
      other = RE2::Regexp.new('(?P<b>z)').match("xyz")
      name = Object.new
      name.define_singleton_method(:to_str) do
        md.send(:initialize_copy, other)
        GC.start

        "b"
      end

      expect(md.begin(name)).to eq(2)
      expect(md.to_a).to eq(["z", "z"])
    end
  end

  describe "#to_a" do
    it "is populated with the match and capturing groups" do
      a = RE2::Regexp.new('w(o)(o)').match('woo').to_a

      expect(a).to eq(["woo", "o", "o"])
    end

    it "populates optional capturing groups with empty strings if they match zero characters" do
      a = RE2::Regexp.new('(\d?)(a)(b)').match('ab').to_a

      expect(a).to eq(["ab", "", "a", "b"])
    end

    it "distinguishes between zero-length matches and unmatched groups" do
      a = RE2::Regexp.new('()(a)?').match('b').to_a

      expect(a).to eq(["", "", nil])
    end

    it "returns UTF-8 strings if the pattern is UTF-8" do
      a = RE2::Regexp.new('w(o)(o)').match('woo').to_a

      expect(a.map(&:encoding)).to all eq(Encoding::UTF_8)
    end

    it "returns ISO-8859-1 strings if the pattern is not UTF-8" do
      a = RE2::Regexp.new('w(o)(o)', utf8: false).match('woo').to_a

      expect(a.map(&:encoding)).to all eq(Encoding::ISO_8859_1)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.to_a }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#[]" do
    it "accesses capturing groups by numerical index", :aggregate_failures do
      md = RE2::Regexp.new('(\d)(\d{2})').match("123")

      expect(md[1]).to eq("1")
      expect(md[2]).to eq("23")
    end

    it "returns a UTF-8 string by numerical index if the pattern is UTF-8" do
      md = RE2::Regexp.new('(\d)(\d{2})').match("123")

      expect(md[1].encoding).to eq(Encoding::UTF_8)
    end

    it "returns a ISO-8859-1 string by numerical index if the pattern is not UTF-8" do
      md = RE2::Regexp.new('(\d)(\d{2})', utf8: false).match("123")

      expect(md[1].encoding).to eq(Encoding::ISO_8859_1)
    end

    it "has the whole match as the 0th item" do
      md = RE2::Regexp.new('(\d)(\d{2})').match("123")

      expect(md[0]).to eq("123")
    end

    it "supports access by numerical ranges", :aggregate_failures do
      md = RE2::Regexp.new('(\d+) (\d+) (\d+)').match("123 456 789")

      expect(md[1..3]).to eq(["123", "456", "789"])
      expect(md[1...3]).to eq(["123", "456"])
    end

    it "supports slicing", :aggregate_failures do
      md = RE2::Regexp.new('(\d+) (\d+) (\d+)').match("123 456 789")

      expect(md[1, 3]).to eq(["123", "456", "789"])
      expect(md[1, 2]).to eq(["123", "456"])
    end

    it "returns nil if attempting to access non-existent capturing groups by index", :aggregate_failures do
      md = RE2::Regexp.new('(\d+)').match('bob 123')

      expect(md[2]).to be_nil
      expect(md[3]).to be_nil
    end

    it "allows access by string names when there are named groups" do
      md = RE2::Regexp.new('(?P<numbers>\d+)').match('bob 123')

      expect(md["numbers"]).to eq("123")
    end

    it "allows access by symbol names when there are named groups" do
      md = RE2::Regexp.new('(?P<numbers>\d+)').match('bob 123')

      expect(md[:numbers]).to eq("123")
    end

    it "allows access using a UTF-8 name and a UTF-8 pattern" do
      re = RE2::Regexp.new('(?P<café>\d+)', log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      md = re.match('bob 123')

      expect(md[:café]).to eq("123")
    end

    it "allows access using a Latin-1 name and a Latin-1 pattern" do
      re = RE2::Regexp.new('(?P<café>\d+)'.encode("ISO-8859-1"), utf8: false, log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      md = re.match('bob 123')

      expect(md["café".encode("ISO-8859-1")]).to eq("123")
    end

    it "allows access by names and indices with mixed groups", :aggregate_failures do
      md = RE2::Regexp.new('(?P<name>\w+)(\s*)(?P<numbers>\d+)').match("bob 123")

      expect(md["name"]).to eq("bob")
      expect(md[:name]).to eq("bob")
      expect(md[2]).to eq(" ")
      expect(md["numbers"]).to eq("123")
      expect(md[:numbers]).to eq("123")
    end

    it "returns an empty string for a zero-length capturing group" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md[1]).to eq("")
    end

    it "returns nil if no such named group exists", :aggregate_failures do
      md = RE2::Regexp.new('(\d+)').match("bob 123")

      expect(md["missing"]).to be_nil
      expect(md[:missing]).to be_nil
    end

    it "raises an error if given an inappropriate index" do
      md = RE2::Regexp.new('(\d+)').match("bob 123")

      expect { md[nil] }.to raise_error(TypeError)
    end

    it "returns UTF-8 encoded strings by default", :aggregate_failures do
      md = RE2::Regexp.new('(?P<name>\S+)').match("bob")

      expect(md[0].encoding.name).to eq("UTF-8")
      expect(md["name"].encoding.name).to eq("UTF-8")
      expect(md[:name].encoding.name).to eq("UTF-8")
    end

    it "returns Latin 1 strings encoding when utf-8 is false", :aggregate_failures do
      md = RE2::Regexp.new('(?P<name>\S+)', utf8: false).match('bob')

      expect(md[0].encoding.name).to eq("ISO-8859-1")
      expect(md["name"].encoding.name).to eq("ISO-8859-1")
      expect(md[:name].encoding.name).to eq("ISO-8859-1")
    end

    it "handles null bytes in symbol names" do
      md = RE2::Regexp.new('(?P<name>\S+)').match("bob")

      expect(md[:"name\0b"]).to be_nil
    end

    it "supports GC compaction" do
      md = RE2::Regexp.new('(wo{2})').match('woohoo' * 5)
      GC.compact

      expect(md[1]).to eq("woo")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate[0] }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#string" do
    it "returns the original string to match against" do
      re = RE2::Regexp.new('(\D+)').match("bob")

      expect(re.string).to eq("bob")
    end

    it "returns a copy, not the actual original" do
      string = +"bob"
      re = RE2::Regexp.new('(\D+)').match(string)

      expect(re.string).to_not equal(string)
    end

    it "returns a frozen string" do
      re = RE2::Regexp.new('(\D+)').match("bob")

      expect(re.string).to be_frozen
    end

    it "does not copy the string if it was already frozen" do
      string = "bob"
      re = RE2::Regexp.new('(\D+)').match(string)

      expect(re.string).to equal(string)
    end

    it "does not copy the string if it was an already frozen String subclass" do
      string = StringSubclass.new("bob").freeze
      re = RE2::Regexp.new('(\D+)').match(string)

      expect(re.string).to equal(string)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.string }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  it "is unaffected by Ruby replacing the buffer of the string", :aggregate_failures do
    contents = "#{'x' * 100} alice=123 #{'y' * 3000}"
    interned = -contents.dup
    string = StringSubclass.frozen_with_replaceable_buffer(contents)
    md = RE2::Regexp.new('(?P<name>\w+)=(?P<number>\d+)').match(string)

    # Swap the buffer of string for that of interned, freeing the original.
    string.dedup

    expect(md.string).to equal(string)
    expect(md.to_a).to eq(["alice=123", "alice", "123"])
    expect(md[0]).to eq("alice=123")
    expect(md[:number]).to eq("123")
    expect(md.captures).to eq(["alice", "123"])
    expect(md.named_captures).to eq("name" => "alice", "number" => "123")
    expect(md.pre_match).to eq("#{'x' * 100} ")
    expect(md.post_match).to eq(" #{'y' * 3000}")
    expect(md.begin(0)).to eq(101)
    expect(md.end(0)).to eq(110)
    expect(md.offset(:number)).to eq([107, 110])
    expect(md.bytebegin(0)).to eq(101)
    expect(md.byteend(0)).to eq(110)
    expect(md.byteoffset(:name)).to eq([101, 106])
    expect(md.match_length(0)).to eq(9)
    expect(md.dup.to_a).to eq(["alice=123", "alice", "123"])
    expect(interned).to eq(contents)
  end

  it "is unaffected by Ruby replacing the buffer of the string while creating the match data", :aggregate_failures do
    contents = "#{'x' * 100} alice=123 #{'y' * 3000}"
    interned = -contents.dup
    string = String.new(contents, capacity: contents.bytesize).freeze

    # A plain frozen String can still be given a singleton class, after which
    # String#dedup swaps its buffer for that of interned, freeing the
    # original.
    described_class.class_eval do
      define_method(:initialize) do
        string.singleton_class
        string.dedup
      end
    end

    begin
      md = RE2::Regexp.new('(\w+)=(\d+)').match(string)
    ensure
      described_class.send(:remove_method, :initialize)
    end

    expect(md.string).to equal(string)
    expect(md.to_a).to eq(["alice=123", "alice", "123"])
    expect(md.byteoffset(0)).to eq([101, 110])
    expect(interned).to eq(contents)
  end

  describe "#size" do
    it "returns the number of capturing groups plus the matching string" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("1234 56")

      expect(md.size).to eq(3)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.size }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#length" do
    it "returns the number of capturing groups plus the matching string" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("1234 56")

      expect(md.length).to eq(3)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.length }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#regexp" do
    it "returns the original RE2::Regexp used" do
      re = RE2::Regexp.new('(\d+)')
      md = re.match("123")

      expect(md.regexp).to equal(re)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.regexp }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#inspect" do
    it "returns a text representation of the object and indices" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("1234 56")

      expect(md.inspect).to eq('#<RE2::MatchData "1234 56" 1:"1234" 2:"56">')
    end

    it "represents missing matches as nil" do
      md = RE2::Regexp.new('(\d+) (\d+)?').match("1234 ")

      expect(md.inspect).to eq('#<RE2::MatchData "1234 " 1:"1234" 2:nil>')
    end

    it "represents zero-length capturing groups as empty strings" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.inspect).to eq('#<RE2::MatchData "" 1:"">')
    end

    it "supports matches with null bytes" do
      md = RE2::Regexp.new("(\\w\0\\w) (\\w\0\\w)").match("a\0b c\0d")

      expect(md.inspect).to eq("#<RE2::MatchData \"a\0b c\0d\" 1:\"a\0b\" 2:\"c\0d\">")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.inspect }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#to_s" do
    it "returns the matching part of the original string" do
      md = RE2::Regexp.new('(\d{2,5})').match("one two 23456")

      expect(md.to_s).to eq("23456")
    end

    it "returns an empty string for a zero-length match" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.to_s).to eq("")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.to_s }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#to_ary" do
    it "allows the object to be expanded with an asterisk", :aggregate_failures do
      md = RE2::Regexp.new('(\d+) (\d+)').match("1234 56")
      m1, m2, m3 = *md

      expect(m1).to eq("1234 56")
      expect(m2).to eq("1234")
      expect(m3).to eq("56")
    end
  end

  describe "#begin" do
    it "returns the offset of the start of a match by index" do
      md = RE2::Regexp.new('(wo{2})').match('a woohoo')

      expect(md.string[md.begin(0)..-1]).to eq('woohoo')
    end

    it "returns the offset of the start of a match by string name" do
      md = RE2::Regexp.new('(?P<foo>fo{2})').match('a foobar')

      expect(md.string[md.begin('foo')..-1]).to eq('foobar')
    end

    it "returns the offset of the start of a match by symbol name" do
      md = RE2::Regexp.new('(?P<foo>fo{2})').match('a foobar')

      expect(md.string[md.begin(:foo)..-1]).to eq('foobar')
    end

    it "returns the offset of the start of a match by non-ASCII symbol name" do
      re = RE2::Regexp.new('(?P<café>fo{2})', log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      md = re.match('a foobar')

      expect(md.string[md.begin(:café)..-1]).to eq('foobar')
    end

    it "returns the offset of the start of a match by Latin-1 string name" do
      re = RE2::Regexp.new('(?P<café>fo{2})'.encode("ISO-8859-1"), utf8: false, log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      md = re.match('a foobar')

      expect(md.string[md.begin("café".encode("ISO-8859-1"))..-1]).to eq('foobar')
    end

    it "returns the offset of the start of a match by something that can be coerced to a String" do
      md = RE2::Regexp.new('(?P<foo>fo{2})').match('a foobar')

      expect(md.string[md.begin(StringLike.new("foo"))..-1]).to eq('foobar')
    end

    it "returns the offset despite multibyte characters" do
      md = RE2::Regexp.new('(Ruby)').match('I ♥ Ruby')

      expect(md.string[md.begin(0)..-1]).to eq('Ruby')
    end

    it "returns the offset for a zero-length capturing group" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.begin(1)).to eq(0)
    end

    it "returns nil for non-existent numerical matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.begin(10)).to be_nil
    end

    it "returns nil for negative numerical matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.begin(-4)).to be_nil
    end

    it "returns nil for non-existent named matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.begin('foo')).to be_nil
    end

    it "returns nil for non-existent symbol named matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.begin(:foo)).to be_nil
    end

    it "raises a type error if given an invalid name or number" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect { md.begin(nil) }.to raise_error(TypeError)
    end

    it "supports GC compaction" do
      md = RE2::Regexp.new('(wo{2})').match('woohoo' * 5)
      GC.compact

      expect(md.string[md.begin(0)..-1]).to eq('woohoo' * 5)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.begin(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#end" do
    it "returns the offset of the character following the end of a match" do
      md = RE2::Regexp.new('(wo{2})').match('a woohoo')

      expect(md.string[0...md.end(0)]).to eq('a woo')
    end

    it "returns the offset of a match by string name" do
      md = RE2::Regexp.new('(?P<foo>fo{2})').match('a foobar')

      expect(md.string[0...md.end('foo')]).to eq('a foo')
    end

    it "returns the offset of a match by symbol name" do
      md = RE2::Regexp.new('(?P<foo>fo{2})').match('a foobar')

      expect(md.string[0...md.end(:foo)]).to eq('a foo')
    end

    it "returns the offset of a match by something that can be coerced to a String" do
      md = RE2::Regexp.new('(?P<foo>fo{2})').match('a foobar')

      expect(md.string[0...md.end(StringLike.new("foo"))]).to eq('a foo')
    end

    it "returns the offset despite multibyte characters" do
      md = RE2::Regexp.new('(Ruby)').match('I ♥ Ruby')

      expect(md.string[0...md.end(0)]).to eq('I ♥ Ruby')
    end

    it "returns the offset for a zero-length capturing group" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.end(1)).to eq(0)
    end

    it "returns nil for non-existent numerical matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.end(10)).to be_nil
    end

    it "returns nil for negative numerical matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.end(-4)).to be_nil
    end

    it "returns nil for non-existent named matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.end('foo')).to be_nil
    end

    it "returns nil for non-existent symbol named matches" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect(md.end(:foo)).to be_nil
    end

    it "raises a type error if given an invalid name or number" do
      md = RE2::Regexp.new('(\d)').match('123')

      expect { md.end(nil) }.to raise_error(TypeError)
    end

    it "supports GC compaction" do
      md = RE2::Regexp.new('(wo{2})').match('woohoo' * 5)
      GC.compact

      expect(md.string[0...md.end(0)]).to eq('woo')
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.end(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#pre_match" do
    it "returns the portion of the string before the match" do
      md = RE2::Regexp.new('(\d+)').match("bob 123 456")

      expect(md.pre_match).to eq("bob ")
    end

    it "returns an empty string when the match starts at the beginning" do
      md = RE2::Regexp.new('(\w+)').match("bob 123")

      expect(md.pre_match).to eq("")
    end

    it "supports multibyte characters" do
      md = RE2::Regexp.new('(\d+)').match("I ♥ 123")

      expect(md.pre_match).to eq("I ♥ ")
    end

    it "returns UTF-8 strings by default" do
      md = RE2::Regexp.new('(\d+)').match("abc 123")

      expect(md.pre_match.encoding).to eq(Encoding::UTF_8)
    end

    it "returns ISO-8859-1 strings if the pattern is not UTF-8" do
      md = RE2::Regexp.new('(\d+)', utf8: false).match("abc 123")

      expect(md.pre_match.encoding).to eq(Encoding::ISO_8859_1)
    end

    it "returns the text before a zero-length match" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.pre_match).to eq("")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.pre_match }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#post_match" do
    it "returns the portion of the string after the match" do
      md = RE2::Regexp.new('(\d+)').match("bob 123 456")

      expect(md.post_match).to eq(" 456")
    end

    it "returns an empty string when the match ends at the end" do
      md = RE2::Regexp.new('(\d+)$').match("bob 123")

      expect(md.post_match).to eq("")
    end

    it "supports multibyte characters" do
      md = RE2::Regexp.new('(\d+)').match("123 ♥ world")

      expect(md.post_match).to eq(" ♥ world")
    end

    it "returns UTF-8 strings by default" do
      md = RE2::Regexp.new('(\d+)').match("abc 123 def")

      expect(md.post_match.encoding).to eq(Encoding::UTF_8)
    end

    it "returns ISO-8859-1 strings if the pattern is not UTF-8" do
      md = RE2::Regexp.new('(\d+)', utf8: false).match("abc 123 def")

      expect(md.post_match.encoding).to eq(Encoding::ISO_8859_1)
    end

    it "returns the text after a zero-length match" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.post_match).to eq("bob")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.post_match }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#bytebegin" do
    it "returns the byte offset of the start of a match by index" do
      md = RE2::Regexp.new('(Ruby)').match("I ♥ Ruby")

      expect(md.bytebegin(0)).to eq(6)
    end

    it "returns the byte offset of the start of a submatch by string name" do
      md = RE2::Regexp.new('(?P<word>Ruby)').match("I ♥ Ruby")

      expect(md.bytebegin("word")).to eq(6)
    end

    it "returns the byte offset of the start of a submatch by symbol name" do
      md = RE2::Regexp.new('(?P<word>Ruby)').match("I ♥ Ruby")

      expect(md.bytebegin(:word)).to eq(6)
    end

    it "returns nil for an unmatched submatch" do
      md = RE2::Regexp.new('a(b)?').match("ac")

      expect(md.bytebegin(1)).to be_nil
    end

    it "returns nil for a nonexistent submatch" do
      md = RE2::Regexp.new('(a)').match("a")

      expect(md.bytebegin(5)).to be_nil
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.bytebegin(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#byteend" do
    it "returns the byte offset after the end of a match by index" do
      md = RE2::Regexp.new('(Ruby)').match("I ♥ Ruby")

      expect(md.byteend(0)).to eq(10)
    end

    it "returns the byte offset after the end of a submatch by string name" do
      md = RE2::Regexp.new('(?P<heart>♥)').match("I ♥ Ruby")

      expect(md.byteend("heart")).to eq(5)
    end

    it "returns the byte offset after the end of a submatch by symbol name" do
      md = RE2::Regexp.new('(?P<heart>♥)').match("I ♥ Ruby")

      expect(md.byteend(:heart)).to eq(5)
    end

    it "returns nil for an unmatched submatch" do
      md = RE2::Regexp.new('a(b)?').match("ac")

      expect(md.byteend(1)).to be_nil
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.byteend(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#byteoffset" do
    it "returns the byte offsets of a match by index" do
      md = RE2::Regexp.new('(Ruby)').match("I ♥ Ruby")

      expect(md.byteoffset(0)).to eq([6, 10])
    end

    it "returns the byte offsets of a submatch by string name" do
      md = RE2::Regexp.new('(?P<heart>♥)').match("I ♥ Ruby")

      expect(md.byteoffset("heart")).to eq([2, 5])
    end

    it "returns the byte offsets of a submatch by symbol name" do
      md = RE2::Regexp.new('(?P<heart>♥)').match("I ♥ Ruby")

      expect(md.byteoffset(:heart)).to eq([2, 5])
    end

    it "can be used to slice the original string by bytes" do
      md = RE2::Regexp.new('(Ruby)').match("I ♥ Ruby")

      expect(md.string.byteslice(*md.byteoffset(1))).to eq("Ruby")
    end

    it "returns nil for an unmatched submatch" do
      md = RE2::Regexp.new('a(b)?').match("ac")

      expect(md.byteoffset(1)).to be_nil
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.byteoffset(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#offset" do
    it "returns the offset of a match by index" do
      md = RE2::Regexp.new('ob (\d+)').match("bob 123")

      expect(md.offset(0)).to eq([1, 7])
    end

    it "returns the offset of a submatch by index" do
      md = RE2::Regexp.new('ob (\d+)').match("bob 123")

      expect(md.offset(1)).to eq([4, 7])
    end

    it "returns the offset of a match by string name" do
      md = RE2::Regexp.new('(?P<number>\d+)').match("bob 123")

      expect(md.offset("number")).to eq([4, 7])
    end

    it "returns the offset of a match by symbol name" do
      md = RE2::Regexp.new('(?P<number>\d+)').match("bob 123")

      expect(md.offset(:number)).to eq([4, 7])
    end

    it "returns character offsets despite multibyte characters" do
      md = RE2::Regexp.new('(Ruby)').match("I ♥ Ruby")

      expect(md.offset(0)).to eq([4, 8])
    end

    it "returns identical offsets for a zero-length capturing group" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.offset(1)).to eq([0, 0])
    end

    it "returns nil for non-existent numerical matches" do
      md = RE2::Regexp.new('(\d)').match("123")

      expect(md.offset(10)).to be_nil
    end

    it "returns nil for non-existent named matches" do
      md = RE2::Regexp.new('(\d)').match("123")

      expect(md.offset("foo")).to be_nil
    end

    it "raises a type error if given an invalid name or number" do
      md = RE2::Regexp.new('(\d)').match("123")

      expect { md.offset(nil) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.offset(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#match_length" do
    it "returns the length of the overall match" do
      md = RE2::Regexp.new('ob (\d+)').match("bob 123")

      expect(md.match_length(0)).to eq(6)
    end

    it "returns the length of a submatch by index" do
      md = RE2::Regexp.new('ob (\d+)').match("bob 123")

      expect(md.match_length(1)).to eq(3)
    end

    it "returns the length of a match by string name" do
      md = RE2::Regexp.new('(?P<number>\d+)').match("bob 123")

      expect(md.match_length("number")).to eq(3)
    end

    it "returns the length of a match by symbol name" do
      md = RE2::Regexp.new('(?P<number>\d+)').match("bob 123")

      expect(md.match_length(:number)).to eq(3)
    end

    it "returns character length despite multibyte characters" do
      md = RE2::Regexp.new('(♥ Ruby)').match("I ♥ Ruby!")

      expect(md.match_length(0)).to eq(6)
    end

    it "returns zero for a zero-length capturing group" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.match_length(1)).to eq(0)
    end

    it "returns nil for non-existent numerical matches" do
      md = RE2::Regexp.new('(\d)').match("123")

      expect(md.match_length(10)).to be_nil
    end

    it "returns nil for non-existent named matches" do
      md = RE2::Regexp.new('(\d)').match("123")

      expect(md.match_length("foo")).to be_nil
    end

    it "raises a type error if given an invalid name or number" do
      md = RE2::Regexp.new('(\d)').match("123")

      expect { md.match_length(nil) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.match_length(0) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#values_at" do
    it "returns match values at the given indices" do
      md = RE2::Regexp.new('(\d+) (\d+) (\d+)').match("123 456 789")

      expect(md.values_at(1, 3)).to eq(["123", "789"])
    end

    it "returns match values by named groups" do
      md = RE2::Regexp.new('(?P<a>\d+) (?P<b>\d+)').match("123 456")

      expect(md.values_at(:a, :b)).to eq(["123", "456"])
    end

    it "supports a mix of indices and names" do
      md = RE2::Regexp.new('(?P<a>\d+) (\d+)').match("123 456")

      expect(md.values_at(2, :a)).to eq(["456", "123"])
    end

    it "returns nil for non-existent indices" do
      md = RE2::Regexp.new('(\d+)').match("123")

      expect(md.values_at(1, 5)).to eq(["123", nil])
    end

    it "returns nil for non-existent names" do
      md = RE2::Regexp.new('(?P<a>\d+)').match("123")

      expect(md.values_at(:a, :z)).to eq(["123", nil])
    end

    it "returns an empty string for a zero-length capturing group" do
      md = RE2::Regexp.new('()(b)').match("bob")

      expect(md.values_at(1, 2)).to eq(["", "b"])
    end

    it "returns the full match when given index 0" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("123 456")

      expect(md.values_at(0, 1)).to eq(["123 456", "123"])
    end

    it "returns an empty array if given no arguments" do
      md = RE2::Regexp.new('(\d+) (\d+)').match("123 456")

      expect(md.values_at).to be_empty
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.values_at(1) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#deconstruct" do
    it "returns all capturing groups" do
      md = RE2::Regexp.new('w(o)(o)').match('woo')

      expect(md.deconstruct).to eq(['o', 'o'])
    end

    it "includes optional capturing groups as nil" do
      md = RE2::Regexp.new('w(.)(.)(.)?').match('woo')

      expect(md.deconstruct).to eq(['o', 'o', nil])
    end

    it "includes zero-length capturing groups as empty strings" do
      md = RE2::Regexp.new('()').match("bob")

      expect(md.deconstruct).to eq([""])
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.deconstruct }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#captures" do
    it "returns all capturing groups" do
      md = RE2::Regexp.new('w(o)(o)').match('woo')

      expect(md.captures).to eq(['o', 'o'])
    end

    it "includes optional capturing groups as nil" do
      md = RE2::Regexp.new('w(.)(.)(.)?').match('woo')

      expect(md.captures).to eq(['o', 'o', nil])
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.captures }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#named_captures" do
    it "returns a hash of capturing group names to matched strings" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.named_captures).to eq("numbers" => "123", "letters" => "abc")
    end

    it "returns an empty hash if there are no named capturing groups" do
      md = RE2::Regexp.new('(\d+)').match('123')

      expect(md.named_captures).to be_empty
    end

    it "returns unmatched optional groups as nil" do
      md = RE2::Regexp.new('(?P<a>\d+) (?P<b>\w+)?').match('123 ')

      expect(md.named_captures).to eq("a" => "123", "b" => nil)
    end

    it "returns an empty string for a zero-length named capturing group" do
      md = RE2::Regexp.new('(?P<empty>)(?P<word>\w+)').match("bob")

      expect(md.named_captures).to eq("empty" => "", "word" => "bob")
    end

    it "returns UTF-8 names even for Latin-1 patterns" do
      md = RE2::Regexp.new('(?P<numbers>\d+)', utf8: false).match('123')
      key = md.named_captures.keys.first

      expect(key.encoding).to eq(Encoding::UTF_8)
    end

    it "returns symbol keys when symbolize_names: true" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.named_captures(symbolize_names: true)).to eq(numbers: "123", letters: "abc")
    end

    it "returns garbage-collectable symbol keys when symbolize_names: true" do
      md = RE2::Regexp.new('(?P<collectable_named_capture>\d+)').match('123')
      key = md.named_captures(symbolize_names: true).keys.first

      expect(ObjectSpace.each_object(Symbol)).to include(key)
    end

    it "correctly encodes non-ASCII capturing group names as symbols" do
      re = RE2::Regexp.new('(?P<café>\d+)', log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      expect(re.match('123').named_captures(symbolize_names: true)).to eq(café: "123")
    end

    it "returns string keys when symbolize_names: false" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.named_captures(symbolize_names: false)).to eq("numbers" => "123", "letters" => "abc")
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.named_captures }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#names" do
    it "returns an array of names of named capturing groups" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.names).to eq(["letters", "numbers"])
    end

    it "returns an empty array if there are no named capturing groups" do
      md = RE2::Regexp.new('(\d+)').match('123')

      expect(md.names).to be_empty
    end

    it "returns UTF-8 strings if the pattern is UTF-8" do
      md = RE2::Regexp.new('(?P<numbers>\d+)').match('123')

      expect(md.names.first.encoding).to eq(Encoding::UTF_8)
    end

    it "returns UTF-8 strings if the pattern is not UTF-8" do
      md = RE2::Regexp.new('(?P<numbers>\d+)', utf8: false).match('123')

      expect(md.names.first.encoding).to eq(Encoding::UTF_8)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.names }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#deconstruct_keys" do
    it "returns all named captures if given nil" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.deconstruct_keys(nil)).to eq(numbers: '123', letters: 'abc')
    end

    it "returns garbage-collectable symbol keys if given nil" do
      md = RE2::Regexp.new('(?P<collectable_deconstructed_key>\d+)').match('123')
      key = md.deconstruct_keys(nil).keys.first

      expect(ObjectSpace.each_object(Symbol)).to include(key)
    end

    it "returns UTF-8 named captures for a Latin-1 pattern if given nil" do
      re = RE2::Regexp.new('(?P<café>\d+) (?P<letters>[a-zA-Z]+)'.encode("ISO-8859-1"), utf8: false, log_errors: false)
      skip "Underlying RE2 does not support non-ASCII capturing group names" unless re.ok?

      md = re.match('123 abc')

      expect(md.deconstruct_keys(nil)).to eq(café: '123', letters: 'abc')
    end

    it "returns only named captures if given names" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.deconstruct_keys([:numbers])).to eq(numbers: '123')
    end

    it "returns named captures up until an invalid name is given" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.deconstruct_keys([:numbers, :punctuation])).to eq(numbers: '123')
    end

    it "returns an empty hash if given more capture names than exist" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect(md.deconstruct_keys([:numbers, :letters, :punctuation])).to eq({})
    end

    it "returns an empty hash if there are no named capturing groups" do
      md = RE2::Regexp.new('(\d+) ([a-zA-Z]+)').match('123 abc')

      expect(md.deconstruct_keys(nil)).to eq({})
    end

    it "returns an empty string for a zero-length named capturing group" do
      md = RE2::Regexp.new('(?P<empty>)(?P<word>\w+)').match("bob")

      expect(md.deconstruct_keys(nil)).to eq(empty: "", word: "bob")
    end

    it "raises an error if given a non-array of keys" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect { md.deconstruct_keys(0) }.to raise_error(TypeError)
    end

    it "raises an error if given keys as non-symbols" do
      md = RE2::Regexp.new('(?P<numbers>\d+) (?P<letters>[a-zA-Z]+)').match('123 abc')

      expect { md.deconstruct_keys([0]) }.to raise_error(TypeError)
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate.deconstruct_keys(nil) }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#==" do
    it "returns true for matches with the same regexp, text, and offsets" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("abc 123")).to eq(re.match("abc 123"))
    end

    it "returns true for matches against equal but distinct regexps" do
      md = RE2::Regexp.new('(\d+)').match("abc 123")

      expect(md).to eq(RE2::Regexp.new('(\d+)').match("abc 123"))
    end

    it "returns true for matches against a copy of the text" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("abc 123")).to eq(re.match("abc 123".dup))
    end

    it "returns true for matches with unmatched optional groups" do
      re = RE2::Regexp.new('a(b)?')

      expect(re.match("ac")).to eq(re.match("ac"))
    end

    it "returns false for matches against different text" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("abc 123")).not_to eq(re.match("abc 456"))
    end

    it "returns false for the same captures at different offsets" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("123 abc")).not_to eq(re.match("abc 123"))
    end

    it "returns false for matches against regexps with different options" do
      md = RE2::Regexp.new('(abc)').match("abc")

      expect(md).not_to eq(RE2::Regexp.new('(abc)', case_sensitive: false).match("abc"))
    end

    it "returns false for matches with a different number of submatches" do
      re = RE2::Regexp.new('(a)(b)')

      expect(re.match("ab")).not_to eq(re.match("ab", submatches: 1))
    end

    it "returns false for a non-MatchData" do
      expect(RE2::Regexp.new('(a)').match("a")).not_to eq("a")
    end

    it "is aliased to eql?" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("abc 123")).to eql(re.match("abc 123"))
    end

    it "raises an error when called on an uninitialized object" do
      expect { described_class.allocate == RE2::Regexp.new('(a)').match("a") }.to raise_error(TypeError, /uninitialized RE2::MatchData/)
    end
  end

  describe "#hash" do
    it "is the same for equal matches" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("abc 123").hash).to eq(re.match("abc 123").hash)
    end

    it "differs for matches at different offsets" do
      re = RE2::Regexp.new('(\d+)')

      expect(re.match("123 abc").hash).not_to eq(re.match("abc 123").hash)
    end

    it "allows matches to be used as Hash keys" do
      re = RE2::Regexp.new('(\d+)')
      hash = { re.match("abc 123") => :found }

      expect(hash[re.match("abc 123")]).to eq(:found)
    end

    it "allows matches to be deduplicated" do
      re = RE2::Regexp.new('(\d+)')

      expect([re.match("abc 123"), re.match("abc 123")].uniq.size).to eq(1)
    end
  end
end
