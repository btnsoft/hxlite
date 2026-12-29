class Main { static function v() {} static function t(f:()->Any) {} static function main() { t(() -> v()); } }
