interface T { private function go():Void; }
class B implements T { public function new() {} function go():Void trace("go"); }
class P extends B { 
  final all:Array<T>;
  public function new(a) { super(); all = a; }
  public function run() for (t in all) t.go();
}
class Main { static function main() new P([new B()]).run(); }
