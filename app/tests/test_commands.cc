// Script commands: array packing and the wire form.
#include <af/commands.hh>

#include <doctest.h>

using af::Arrays;
using af::Json;

TEST_CASE("arrays survive the wire form") {
  Arrays out;
  const std::vector<double> values{1.5, -2.0, 3.25};
  const std::vector<af::Index> indices{0, 1, 2, 2, 1, 3};
  const std::vector<std::uint8_t> bytes{1, 2, 3, 4, 5};  // not a multiple of 8: exercises padding
  out.add<double>("values", values);
  out.add<af::Index>("triangles", indices, {2, 3});
  out.add<std::uint8_t>("bytes", bytes);

  const Arrays in(out.descriptors(), out.payload());
  CHECK(in.get<double>("values") == values);
  CHECK(in.get<af::Index>("triangles") == indices);
  CHECK(in.shape("triangles") == std::vector<std::size_t>{2, 3});
  CHECK(in.get<std::uint8_t>("bytes") == bytes);
  CHECK(in.has("values"));
  CHECK_FALSE(in.has("missing"));
  CHECK_THROWS_AS(in.get<double>("missing"), af::Error);
}

TEST_CASE("arrays convert between element types") {
  Arrays arrays;
  const std::vector<float> floats{1.0f, 2.5f, -3.0f};
  const std::vector<std::int64_t> wide{0, 7, 42};
  arrays.add<float>("f", floats);
  arrays.add<std::int64_t>("i", wide);
  CHECK(arrays.get<double>("f") == std::vector<double>{1.0, 2.5, -3.0});
  CHECK(arrays.get<af::Index>("i") == std::vector<af::Index>{0, 7, 42});
  CHECK(arrays.get<int>("f") == std::vector<int>{1, 2, -3});
}

TEST_CASE("points are N x 3 arrays of doubles") {
  const std::vector<af::Vec3> points{{1, 2, 3}, {4, 5, 6}};
  Arrays arrays;
  arrays.addPoints("p", points);
  CHECK(arrays.shape("p") == std::vector<std::size_t>{2, 3});
  const std::vector<af::Vec3> back = Arrays(arrays.descriptors(), arrays.payload()).points("p");
  REQUIRE(back.size() == 2);
  CHECK(back[1] == points[1]);

  Arrays bad;
  bad.add<double>("p", std::vector<double>{1, 2, 3, 4});
  CHECK_THROWS_AS(bad.points("p"), af::Error);
}

TEST_CASE("malformed array descriptions are rejected") {
  const std::vector<std::byte> payload(8);
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"f8","shape":[2]}])"), payload), af::Error);  // too short
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"x9","shape":[1]}])"), payload), af::Error);  // bad dtype
}

TEST_CASE("an array without dimensions holds one element, which must be in the data") {
  const std::vector<std::byte> none, one(8);
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"f8","shape":[]}])"), none), af::Error);
  CHECK_NOTHROW(Arrays(Json::parse(R"([{"name":"a","dtype":"f8","shape":[]}])"), one));
  // ... and not beyond it either: the second array starts where the data ends.
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"f8","shape":[1]},{"name":"b","dtype":"f8","shape":[]}])"), one),
                  af::Error);
  CHECK_NOTHROW(Arrays(Json::parse(R"([{"name":"a","dtype":"f8","shape":[1]},{"name":"b","dtype":"f8","shape":[0]}])"), one));
}

TEST_CASE("oversized and misshapen arrays are rejected") {
  const std::vector<std::byte> none;
  // A shape whose byte size wraps around to 0 in 32-bit arithmetic.
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"f8","shape":[536870912]}])"), none), af::Error);
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"u1","shape":[65536,65536,65536]}])"), none), af::Error);
  CHECK_THROWS_AS(Arrays(Json::parse(R"([{"name":"a","dtype":"u1","shape":[-1]}])"), none), std::exception);

  // 3 x 2 is six numbers, but not points.
  Arrays transposed;
  transposed.add<double>("p", std::vector<double>{1, 2, 3, 4, 5, 6}, {3, 2});
  CHECK_THROWS_AS(transposed.points("p"), af::Error);
  CHECK_THROWS_AS(transposed.requireColumns("p", 3), af::Error);
  CHECK_NOTHROW(transposed.requireColumns("p", 2));
}

TEST_CASE("the registry runs commands and reports errors in wire form") {
  af::CommandRegistry registry;
  registry.add("sum", "Sum the array `values`, times {scale}.", [](const Json& args, const Arrays& arrays) {
    double sum = 0;
    for (double v : arrays.get<double>("values")) sum += v;
    af::Reply reply;
    reply.result = sum * args.value("scale", 1.0);
    reply.arrays.add<double>("echo", arrays.get<double>("values"));
    return reply;
  });
  CHECK(registry.has("sum"));
  CHECK(registry.list().size() == 1);
  CHECK_THROWS_AS(registry.call("nope"), af::Error);

  Arrays arrays;
  arrays.add<float>("values", std::vector<float>{1, 2, 3});
  Json request;
  request["cmd"] = "sum";
  request["args"]["scale"] = 2.0;
  request["arrays"] = arrays.descriptors();
  const auto wire = registry.callWire(request.dump(), arrays.payload());
  const Json reply = Json::parse(wire.header);
  CHECK(reply["ok"] == true);
  CHECK(reply["result"] == 12.0);
  CHECK(Arrays(reply["arrays"], wire.payload).get<double>("echo") == std::vector<double>{1, 2, 3});

  // Failures never throw across the wire boundary.
  for (const char* bad : {R"({"cmd":"nope"})", R"({"cmd":"sum"})", "not json"}) {
    const Json error = Json::parse(registry.callWire(bad, {}).header);
    CHECK(error["ok"] == false);
    CHECK(error["error"].get<std::string>().size() > 0);
  }
}
