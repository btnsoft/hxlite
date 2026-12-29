abstract class A { abstract function test<T>():Void; }
class C extends A { function test():Void {} }
class Main { static function main() trace(1); }
