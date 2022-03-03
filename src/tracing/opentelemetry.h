/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#pragma once
#ifndef SRC_TRACING_OPENTELEMETRY_H_
#define SRC_TRACING_OPENTELEMETRY_H_

#include "grpc_propagation.h"

// Used by the stdout tracer config
#include "opentelemetry/trace/noop.h"
#include "opentelemetry/sdk/trace/simple_processor.h"
#include "opentelemetry/sdk/trace/tracer_provider.h"
#include "opentelemetry/exporters/ostream/span_exporter.h"
#include "opentelemetry/exporters/memory/in_memory_span_exporter.h"
// #include "opentelemetry/exporters/jaeger/jaeger_exporter.h"

namespace hindsightgrpc {


namespace trace_sdk = opentelemetry::sdk::trace;
using opentelemetry::trace::TracerProvider;

inline void initStdoutOpenTelemetry() {
  auto exporter = std::unique_ptr<trace_sdk::SpanExporter>(
      new opentelemetry::exporter::trace::OStreamSpanExporter);
  auto processor = std::unique_ptr<trace_sdk::SpanProcessor>(
      new trace_sdk::SimpleSpanProcessor(std::move(exporter)));
  auto provider = nostd::shared_ptr<TracerProvider>(
      new trace_sdk::TracerProvider(std::move(processor)));

  // Set the global trace provider
  trace_api::Provider::SetTracerProvider(provider);

  // Set the global propagator
  initGrpcPropagation();
}

inline void initNoopOpenTelemetry() {
  auto provider = nostd::shared_ptr<TracerProvider>(
      new opentelemetry::trace::NoopTracerProvider());

  // Set the global trace provider
  trace_api::Provider::SetTracerProvider(provider);

  // Set the global propagator
  initGrpcPropagation();
}

inline void initLocalMemoryOpenTelemetry() {
  auto exporter = std::unique_ptr<trace_sdk::SpanExporter>(
      new opentelemetry::exporter::memory::InMemorySpanExporter);
  auto processor = std::unique_ptr<trace_sdk::SpanProcessor>(
      new trace_sdk::SimpleSpanProcessor(std::move(exporter)));
  auto provider = nostd::shared_ptr<TracerProvider>(
      new trace_sdk::TracerProvider(std::move(processor)));

  // Set the global trace provider
  trace_api::Provider::SetTracerProvider(provider);

  // Set the global propagator
  initGrpcPropagation();
}

inline void initJaegerOpenTelemetry(std::string exporter_ip, int exporter_port) {
  // opentelemetry::exporter::jaeger::JaegerExporterOptions opts;
  // opts.endpoint = exporter_ip;
  // opts.server_port = exporter_port;
  // opts.transport_format =
  //     opentelemetry::exporter::jaeger::TransportFormat::kThriftUdpCompact;
  // auto exporter = std::unique_ptr<opentelemetry::sdk::trace::SpanExporter>(
  //     new opentelemetry::exporter::jaeger::JaegerExporter(opts));

  // // Create OTLP http exporter instance
  // // opentelemetry::exporter::otlp::OtlpHttpExporterOptions opts;
  // // opts.url = exporter_ip + std::string(":") + std::to_string(exporter_port);
  // // auto exporter =
  // // std::unique_ptr<opentelemetry::sdk::trace::SpanExporter>(new
  // // opentelemetry::exporter::otlp::OtlpHttpExporter(opts));

  // auto processor = std::unique_ptr<opentelemetry::sdk::trace::SpanProcessor>(
  //     new opentelemetry::sdk::trace::SimpleSpanProcessor(std::move(exporter)));
  // std::vector<std::unique_ptr<opentelemetry::sdk::trace::SpanProcessor>>
  //     processors;
  // processors.push_back(std::move(processor));
  // // Default is an always-on sampler.
  // auto context = std::make_shared<opentelemetry::sdk::trace::TracerContext>(
  //     std::move(processors));
  // auto provider =
  //     opentelemetry::nostd::shared_ptr<opentelemetry::trace::TracerProvider>(
  //         new opentelemetry::sdk::trace::TracerProvider(context));
  // // Set the global trace provider
  // opentelemetry::trace::Provider::SetTracerProvider(provider);

  // Set the global propagator
  initGrpcPropagation();
}

} // namespace hindsightgrpc

#endif  // SRC_TRACING_OPENTELEMETRY_H_