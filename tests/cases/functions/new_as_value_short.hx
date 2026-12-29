class R { public var s:String; public function new(s:String, a = 5) this.s = s + a; }
class Main { static function main() { var f = R.new; trace(f("a").s); } }
