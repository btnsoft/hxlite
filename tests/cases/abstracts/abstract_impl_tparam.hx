abstract class A { abstract function test():Void; }
class C extends A { function test<T>():Void {} }
class Main { static function main() trace(1); }
