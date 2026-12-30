// Build as the main.cpp of a desktop openFrameworks project with ofxTimeMeasurements.
#include "ofxTimeMeasurements.h"
#include "ofAppGLFWWindow.h"
#include <stdexcept>

int main(){
	ofGLFWWindowSettings settings;
	settings.setGLVersion(3, 3);
	settings.setSize(320, 240);
	settings.visible = false;
	auto window = ofCreateWindow(settings);
	auto * timings = ofxTimeMeasurements::instance();
	timings->setSavesSettingsOnExit(false);
	timings->setIdleTimeDecay(0.1f);
	timings->setDeadThreadTimeDecay(0.1f);

	auto drawOverlay = [timings](){
		ofEvents().notifyUpdate();
		ofEvents().notifyDraw();
		return timings->getHeight();
	};
	auto drawWithGL = [&](){
		TSGL_START("intermittent");
			ofClear(0);
		TSGL_STOP("intermittent");
		return drawOverlay();
	};

	const float baseline = drawOverlay();
	const float active = drawWithGL();
	if(active <= baseline) throw std::runtime_error("GL timing did not appear");
	for(bool removeRows : {false, true}){
		timings->setRemoveExpiredTimings(removeRows);
		// Six idle frames cross both decay thresholds and the query readback delay.
		for(int i = 0; i < 6; ++i){
			if(drawOverlay() != active) throw std::runtime_error("Idle GL timing disappeared");
		}
		if(drawWithGL() != active) throw std::runtime_error("Resuming GL changed the row count");
	}
}
