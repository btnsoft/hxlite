abstract O(Float) from Float to Float { @:to public function toString():String return 'huh?'; }
class Main { static inline function w(f) return Std.string(f);
static function main() { var o:O = 0.5; trace(w(o)); } }
