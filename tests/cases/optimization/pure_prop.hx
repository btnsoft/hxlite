class Main { static var x(get, never):Int; @:pure static function get_x() { trace("g"); return 1; } static function main() { x; trace(2); var y = x; } }
