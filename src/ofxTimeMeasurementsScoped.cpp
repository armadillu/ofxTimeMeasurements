/*
 *  ofxTimeMeasurements.h
 *  emptyExample
 *
 *  Created by Oriol Ferrer Mesià on 28/01/11.
 *  Copyright 2011 uri.cat. All rights reserved.
 *
 */

#include "ofxTimeMeasurements.h"
#include "ofxTimeMeasurementsMacros.h"
#include <utility>

#ifndef TIME_MEASUREMENTS_DISABLED

ofxTimeMeasurementsScoped::ofxTimeMeasurementsScoped(std::string key, bool acc)
: acc(acc), key(std::move(key)) {

	if(acc) {
		TS_START_ACC_NIF(this->key);
	} else {
		TS_START_NIF(this->key);
	}
}

ofxTimeMeasurementsScoped::~ofxTimeMeasurementsScoped(){
	if(acc) {
		TS_STOP_ACC_NIF(key);
	} else {
		TS_STOP_NIF(key);
	}
}

#endif
