class Main { static function main() { trace(1); } static function loop(type) { if (type != null) loop(type.args); } }
