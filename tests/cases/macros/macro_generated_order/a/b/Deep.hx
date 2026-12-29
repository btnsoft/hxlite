package a.b;
class Deep implements a.First.Face { public static var k = 4; public static function make() return Other.o; function new() {} }
class Other { public static var o = [for (i in 0...2) i]; }
