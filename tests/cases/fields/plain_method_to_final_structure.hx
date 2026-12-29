class C { public function f() {} public function new() {} }
class Main { static function main() { var a:{final f:Void->Void;} = new C(); a.f(); } }
