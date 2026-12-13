"""Optional cross-check using an existing trusted local Universe checkout and Eigen.
No network, ROS, controller or upstream optimizer. Only pinned numerical fragments
are loaded; the scaffolding and all synthetic inputs belong to this benchmark.
"""
import argparse
import ctypes as ct
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import tempfile

import numpy as np

from lateral_cases import fixtures, trajectory

# Relative to control/autoware_mpc_lateral_controller in Universe
# 8438ad10e9d2f7c94ba5cf4816b45f3c2de7d3e2. File-level hashes precede
# extraction (line numbers inclusive). Do not ship the generated translation unit.
PINS = [
    ('src/mpc.cpp',
     'b0fe871a2c9a8eae0b25a853d9fcf1e123944223b5999cb5ce6983235ad0ceac'),
    ('src/vehicle_model/vehicle_model_bicycle_kinematics.cpp',
     '8ce9d8baa56a2bcc4fbe4ef97bf6972745cbec513cbbda504406224928973680'),
    ('include/autoware/mpc_lateral_controller/mpc.hpp',
     '4a236456f6a23b29aeda55e6f7a099ed97ad70ec6226196b5dd97c40e944e76d'),
    ('src/qp_solver/qp_solver_osqp.cpp',
     'dc499ce2aeffe0cd2fa7a5c3bf0e5ac35e23a83626e8a47fefa81108ee1731eb'),
]

STUBS = r"""
#include <Eigen/Dense>
#include <vector>
#include <iostream>
#include <cmath>
#include <algorithm>
using Eigen::MatrixXd;
using Eigen::VectorXd;
namespace autoware_utils{double deg2rad(double d){return d*M_PI/180.;}}
struct KinematicsBicycleModel {
  double m_wheelbase=2.7,m_steer_lim=.610865,m_steer_tau=.27,m_velocity,m_curvature;
  int m_dim_x=3;
  int getDimX(){return m_dim_x;} int getDimY(){return 2;} int getDimU(){return 1;}
  void setVelocity(double v){m_velocity=v;} void setCurvature(double v){m_curvature=v;}
  void calculateDiscreteMatrix(MatrixXd&,MatrixXd&,MatrixXd&,MatrixXd&,double);
  void calculateReferenceInput(MatrixXd&);
};
@@1:29:70@@
struct MPCWeight{
  double lat_error=1,heading_error=0,steering_input=1,terminal_lat_error=1,terminal_heading_error=.1,
  heading_error_squared_vel=.3,steering_input_squared_vel=.25,lat_jerk=.1,steer_rate=0,steer_acc=1.e-6;
};
struct MPCTrajectory{std::vector<double> vx,k,smooth_k;};
struct MPCMatrix{MatrixXd Aex,Bex,Cex,Wex,Qex,R1ex,R2ex,Uref_ex;};
void export_problem(const MatrixXd& h, const MatrixXd& f_vec, const MatrixXd& a,
     const VectorXd& lb, const VectorXd& ub, const VectorXd& lb_a,
     const VectorXd& ub_a, double* out) {
  @@3:27:49@@
  out=std::copy(h.data(),h.data()+h.size(),out);
  out=std::copy(f.begin(),f.end(),out);
  out=std::copy(osqpA.data(),osqpA.data()+osqpA.size(),out);
  out=std::copy(lower_bound.begin(),lower_bound.end(),out);
  std::copy(upper_bound.begin(),upper_bound.end(),out);
}
struct MPC{
  KinematicsBicycleModel model;
  KinematicsBicycleModel* m_vehicle_model_ptr=&model;
  bool m_is_forward_shift=true;
  double m_ctrl_period=.03,m_steer_lim=.610865,m_raw_steer_cmd_prev=0,m_raw_steer_cmd_pprev=0;
  struct Params{int prediction_horizon=50;double zero_ff_steer_deg=.5,low_curvature_thresh_curvature=0.;
    MPCWeight nominal_weight,low_curvature_weight;} m_param;
  std::vector<std::pair<double,double>> m_steer_rate_lim_map_by_curvature={{.001,40*M_PI/180.},{.002,50*M_PI/180.},{.01,60*M_PI/180.}},
  m_steer_rate_lim_map_by_velocity={{10.,60*M_PI/180.},{15.,50*M_PI/180.},{20.,40*M_PI/180.}};
  @@2:420:425@@
  MPCMatrix generateMPCMatrix(const MPCTrajectory&,double);
  void addSteerWeightR(double,MatrixXd&) const;
  void addSteerWeightF(double,MatrixXd&) const;
  VectorXd calcSteerRateLimitOnTrajectory(const MPCTrajectory&,double) const;
  void run(const MPCMatrix& m,const VectorXd& x0,double prediction_dt,const MPCTrajectory& traj,double current_velocity,
     double *out){
  @@0:842:870@@
  export_problem(H,f,A,lb,ub,lbA,ubA,out);
  }
};
@@0:701:808@@
@@0:892:961@@
@@0:1044:1097@@
extern "C" void ref(double*v,double*k,double*sk,double*x,double p,double pp,double*out){
 MPC m; m.m_raw_steer_cmd_prev=p;m.m_raw_steer_cmd_pprev=pp;
 MPCTrajectory t{{v,v+50},{k,k+50},{sk,sk+50}};
 auto mtx=m.generateMPCMatrix(t,.1);
 m.run(mtx,Eigen::Map<VectorXd>(x,3),.1,t,*v,out);
}
"""


def local_source(root):
    files = []
    for rel, expected in PINS:
        data = (root/rel).read_bytes()
        if sha256(data).hexdigest() != expected:
            raise ValueError(f'unexpected source revision: {rel}')
        files.append(data.decode('utf8').splitlines())

    def extract(match):
        k, lo, hi = map(int, match.groups())
        return '\n'.join(files[k][lo-1:hi])
    return re.sub(r'@@([0-9]+):([0-9]+):([0-9]+)@@', extract, STUBS)


def crosscheck(library):
    ref = ct.CDLL(str(library)).ref
    ref.restype = None
    ref.argtypes = [ct.c_void_p]*4 + [ct.c_double]*2 + [ct.c_void_p]
    for name, frames in fixtures().items():
        errors, scaled = [], []
        for i, data in enumerate(frames):
            v, k, sk, x, p, pp = trajectory(name, i)
            buf = np.full(7750, np.nan)
            ref(v.ctypes.data, k.ctypes.data, sk.ctypes.data, x.ctypes.data,
                p, pp, buf.ctypes.data)
            P = buf[:2500].reshape(50, 50, order='F')
            q = buf[2500:2550]
            A = buf[2550:7550].reshape(100, 50, order='F')
            rows = list(zip(data, (P, q, A, buf[7550:7650], buf[7650:])))
            errors.append([np.max(abs(a-b)) for a, b in rows])
            scaled.append([np.max(abs(a-b)/(1+abs(b))) for a, b in rows])
            if not (np.array_equal(data[2], A) and np.max(scaled[-1]) < 1e-10
                    and np.min(abs(P)) > 1e-9):
                raise RuntimeError(f'mismatch on {name} frame {i}')
        print(name, len(frames), 'max abs P,q,A,l,u', np.max(errors, axis=0),
              'max scaled', np.max(scaled))


def main():
    p = argparse.ArgumentParser()
    p.add_argument('controller', type=Path, help='autoware_mpc_lateral_controller directory')
    p.add_argument('eigen', type=Path, help='directory containing Eigen/Dense')
    args = p.parse_args()
    with tempfile.TemporaryDirectory() as d:
        src, lib = Path(d)/'local.cpp', Path(d)/'local.so'
        src.write_text(local_source(args.controller))
        subprocess.run(['g++', '-std=c++20', '-shared', '-fPIC', '-O1',
                        '-ffp-contract=off', '-I'+str(args.eigen.resolve()),
                        str(src), '-o', str(lib)], timeout=120, check=True)
        crosscheck(lib)


if __name__ == '__main__':
    main()
